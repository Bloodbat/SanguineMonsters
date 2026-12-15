#include "plugin.hpp"
#include "sanguinecomponents.hpp"
#ifndef METAMODULE
#include "seqcomponents.hpp"
#endif
#include "sanguinehelpers.hpp"
#include "sanguinejson.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-but-set-parameter"
#include "pcg_random.hpp"
#pragma GCC diagnostic pop

#include "switches.hpp"
#ifndef METAMODULE
#include "manus.hpp"
#endif

struct SuperSwitch81 : SanguineModule {

	enum ParamIds {
		PARAM_STEP1,
		PARAM_STEP2,
		PARAM_STEP3,
		PARAM_STEP4,
		PARAM_STEP5,
		PARAM_STEP6,
		PARAM_STEP7,
		PARAM_STEP8,
		PARAM_STEPS,
		PARAM_NO_REPEATS,
		PARAM_DECREASE,
		PARAM_INCREASE,
		PARAM_RANDOM,
		PARAM_RESET,
		PARAM_RESET_TO_FIRST_STEP,
		PARAM_ONE_SHOT,
		PARAMS_COUNT
	};

	enum InputIds {
		INPUT_IN1,
		INPUT_IN2,
		INPUT_IN3,
		INPUT_IN4,
		INPUT_IN5,
		INPUT_IN6,
		INPUT_IN7,
		INPUT_IN8,
		INPUT_STEPS,
		INPUT_DECREASE,
		INPUT_INCREASE,
		INPUT_RANDOM,
		INPUT_RESET,
		INPUTS_COUNT
	};

	enum OutputIds {
		OUTPUT_OUT,
		OUTPUTS_COUNT
	};

	enum LightIds {
#ifndef METAMODULE
		LIGHT_EXPANDER,
#endif
#ifdef METAMODULE
		LIGHT_NO_REPEATS,
		LIGHT_RESET_TO_FIRST_STEP,
		LIGHT_ONE_SHOT,
		ENUMS(LIGHT_STEP_1, 2),
		ENUMS(LIGHT_STEP_2, 2),
		ENUMS(LIGHT_STEP_3, 2),
		ENUMS(LIGHT_STEP_4, 2),
		ENUMS(LIGHT_STEP_5, 2),
		ENUMS(LIGHT_STEP_6, 2),
		ENUMS(LIGHT_STEP_7, 2),
		ENUMS(LIGHT_STEP_8, 2),
#endif
		LIGHTS_COUNT
	};

	dsp::BooleanTrigger btDecrease;
	dsp::BooleanTrigger btIncrease;
	dsp::BooleanTrigger btRandom;
	dsp::BooleanTrigger btReset;
	dsp::BooleanTrigger btSteps[superSwitches::kMaxSteps];
	dsp::SchmittTrigger stInputDecrease;
	dsp::SchmittTrigger stInputIncrease;
	dsp::SchmittTrigger stInputRandom;
	dsp::SchmittTrigger stInputReset;
#ifndef METAMODULE
	dsp::SchmittTrigger stDirectSteps[superSwitches::kMaxSteps];
	Manus* manusExpander = nullptr;
#endif

	bool bLastOneShotValue = false;
	bool bLastResetToFirstStepValue = true;
	bool bNoRepeats = false;
	bool bOneShot = false;
	bool bOneShotDone = false;
	bool bResetToFirstStep = true;
	bool bStepsMutex = false;
	bool bResetMutex = false;

	bool bStepsConnected = false;
	bool bResetConnected = false;
	bool bDecreaseConnected = false;
	bool bIncreaseConnected = false;
	bool bRandomConnected = false;
	bool inputsConnected[superSwitches::kMaxSteps] = {};
	bool bOutputConnected = false;

#ifndef METAMODULE
	bool bHasExpander = false;
#endif
	int inChannelCount = 0;
	int randomNum = 0;
	int selectedIn = 0;
	int stepCount = superSwitches::kMaxSteps;
	int stepsDone = 0;

	static const int kLightsFrequency = 16;
	int jitteredLightsFrequency;

	dsp::ClockDivider lightsDivider;

	pcg32 pcgRng;

	SuperSwitch81() {
		config(PARAMS_COUNT, INPUTS_COUNT, OUTPUTS_COUNT, LIGHTS_COUNT);

		configParam(PARAM_STEPS, 1.f, 8.f, 8.f, "Steps", "", 0.f, 1.f, 0.f);
		paramQuantities[PARAM_STEPS]->snapEnabled = true;

		configButton(PARAM_NO_REPEATS, "No random consecutive repeats");
		configButton(PARAM_RESET_TO_FIRST_STEP, "Reset to first step");
		configButton(PARAM_ONE_SHOT, "One shot");

		for (int component = 0; component < superSwitches::kMaxSteps; ++component) {
			int componentNum = component + 1;
			configButton(PARAM_STEP1 + component, string::f("Step %d", componentNum));
			configInput(INPUT_IN1 + component, string::f("Voltage %d", componentNum));
		}
		configInput(INPUT_STEPS, "Step count");

		configButton(PARAM_DECREASE, "Previous step");
		configButton(PARAM_INCREASE, "Next step");
		configButton(PARAM_RANDOM, "Random step");
		configButton(PARAM_RESET, "Reset");

		configInput(INPUT_DECREASE, "Trigger previous step");
		configInput(INPUT_INCREASE, "Trigger next step");
		configInput(INPUT_RANDOM, "Trigger random");
		configInput(INPUT_RESET, "Trigger reset");
		configOutput(OUTPUT_OUT, "Voltage");
		params[PARAM_STEP1].setValue(1);
		params[PARAM_RESET_TO_FIRST_STEP].setValue(1);
		pcgRng = pcg32(static_cast<int>(std::round(system::getUnixTime())));
	};

#ifndef METAMODULE
	void process(const ProcessArgs& args) override {
		for (int input = 0; input < INPUT_STEPS; ++input) {
			inputsConnected[input] = inputs[input].isConnected();
		}

		bStepsConnected = inputs[INPUT_STEPS].isConnected();
		bResetConnected = inputs[INPUT_RESET].isConnected();
		bDecreaseConnected = inputs[INPUT_DECREASE].isConnected();
		bIncreaseConnected = inputs[INPUT_INCREASE].isConnected();
		bRandomConnected = inputs[INPUT_RANDOM].isConnected();
		bOutputConnected = outputs[OUTPUT_OUT].isConnected();

		bool bIsLightsTurn = lightsDivider.process();

		float sampleTime;

		if (bIsLightsTurn) {
			sampleTime = args.sampleTime * jitteredLightsFrequency;

			handleParameterControls();

			lights[LIGHT_EXPANDER].setBrightnessSmooth(
			    bHasExpander * kSanguineButtonLightValue, sampleTime);
		}

		checkReset();

		handleClockControls();

		if (!bHasExpander) {
			for (int stepNum = 0; stepNum < superSwitches::kMaxSteps; ++stepNum) {
				handleStepButtons(stepNum);

				params[stepNum].setValue(stepNum == selectedIn ? 1 : stepNum < stepCount ? 0 : 2);
			}

			inChannelCount = inputs[selectedIn].getChannels();

			copyVoltages();

			setUnselectedInput();

			bResetMutex = false;
		} else {
			for (int stepNum = 0; stepNum < superSwitches::kMaxSteps; ++stepNum) {
				handleStepButtons(stepNum);

				handleExpanderInput(stepNum);

				params[stepNum].setValue(stepNum == selectedIn ? 1 : stepNum < stepCount ? 0 : 2);
			}

			inChannelCount = inputs[selectedIn].getChannels();

			copyVoltages();

			setUnselectedInput();

			if (bIsLightsTurn) {
				setExpanderLights(sampleTime);
			}
			bResetMutex = false;
		}
	}
#else
	void process(const ProcessArgs& args) override {
		bool bIsLightsTurn = lightsDivider.process();

		float sampleTime;

		if (bIsLightsTurn) {
			sampleTime = args.sampleTime * jitteredLightsFrequency;

			handleParameterControls();
		}

		checkReset();

		handleClockControls();

		for (int stepNum = 0; stepNum < superSwitches::kMaxSteps; ++stepNum) {
			handleStepButtons(stepNum);

			params[stepNum].setValue(stepNum == selectedIn ? 1 : stepNum < stepCount ? 0 : 2);
		}

		inChannelCount = inputs[selectedIn].getChannels();

		copyVoltages();

		setUnselectedInput();

		bResetMutex = false;
	}
#endif

	void handleParameterControls() {
		bStepsMutex = false;
		int knobValue = params[PARAM_STEPS].getValue();
		if (bStepsConnected) {
			int newStepCount = round(clamp(inputs[INPUT_STEPS].getVoltage(), 1.f, 8.f));
			if (newStepCount != stepCount) {
				stepCount = newStepCount;
				bStepsMutex = true;
			}
		} else if (knobValue != stepCount) {
			stepCount = knobValue;
			bStepsMutex = true;
		}

		if (selectedIn >= stepCount) {
			params[PARAM_STEP1 + selectedIn].setValue(0);
			selectedIn = stepCount - 1;
			params[PARAM_STEP1 + selectedIn].setValue(1);
		}

		bNoRepeats = params[PARAM_NO_REPEATS].getValue();
		bResetToFirstStep = params[PARAM_RESET_TO_FIRST_STEP].getValue();
		if (!bLastResetToFirstStepValue && bResetToFirstStep) {
			selectedIn = 0;
		}
		bLastResetToFirstStepValue = bResetToFirstStep;
		bOneShot = params[PARAM_ONE_SHOT].getValue();
		if (bOneShot && (bOneShot != bLastOneShotValue)) {
			bOneShotDone = false;
			stepsDone = 0;
		}
		bLastOneShotValue = bOneShot;
	}

	void checkReset() {
		if ((bResetConnected && stInputReset.process(inputs[INPUT_RESET].getVoltage())) ||
		    btReset.process(params[PARAM_RESET].getValue())) {
			doResetTrigger();
		}
	}

	void handleClockControls() {
		if (!bOneShot || !bOneShotDone) {
			if ((bDecreaseConnected &&
			        stInputDecrease.process(inputs[INPUT_DECREASE].getVoltage())) ||
			    btDecrease.process(params[PARAM_DECREASE].getValue())) {
				doDecreaseTrigger();
			}

			if ((bIncreaseConnected &&
			        stInputIncrease.process(inputs[INPUT_INCREASE].getVoltage())) ||
			    btIncrease.process(params[PARAM_INCREASE].getValue())) {
				doIncreaseTrigger();
			}

			if ((bRandomConnected && stInputRandom.process(inputs[INPUT_RANDOM].getVoltage())) ||
			    btRandom.process(params[PARAM_RANDOM].getValue())) {
				doRandomTrigger();
			}
		}
	}

	void handleStepButtons(const int stepNum) {
		const int currentIn = PARAM_STEP1 + stepNum;
		if (stepNum < stepCount && !bResetMutex && (!bOneShot || !bOneShotDone) &&
		    btSteps[stepNum].process(params[currentIn].getValue() && !bStepsMutex)) {
			selectedIn = stepNum;
		}
	}

	void copyVoltages() {
		if (selectedIn >= 0 && inputsConnected[selectedIn] && bOutputConnected) {
			float* inVoltages = inputs[INPUT_IN1 + selectedIn].getVoltages(0);
			outputs[OUTPUT_OUT].setChannels(inChannelCount);
			outputs[OUTPUT_OUT].writeVoltages(inVoltages);
		}
	}

	void setUnselectedInput() {
		int activeIn = INPUT_IN1 + selectedIn;
		if (!inputsConnected[activeIn]) {
			outputs[OUTPUT_OUT].setChannels(0);
		}
	}

	void doDecreaseTrigger() {
		--selectedIn;

		if (selectedIn < 0) {
			selectedIn = stepCount - 1;
		}

		++stepsDone;
		if (bOneShot && stepsDone == stepCount) {
			bOneShotDone = true;
		}
		if (stepsDone > stepCount) {
			stepsDone = 0;
		}
	}

	void doIncreaseTrigger() {
		++selectedIn;

		if (selectedIn >= stepCount) {
			selectedIn = 0;
		}

		++stepsDone;
		if (bOneShot && stepsDone == stepCount) {
			bOneShotDone = true;
		}

		if (stepsDone > stepCount) {
			stepsDone = 0;
		}
	};

	void doRandomTrigger() {
		if (!bNoRepeats) {
			selectedIn = pcgRng(stepCount);
		} else {
			randomNum = selectedIn;
			while (randomNum == selectedIn)
				randomNum = pcgRng(stepCount);
			selectedIn = randomNum;
		}

		++stepsDone;
		if (bOneShot && stepsDone == stepCount) {
			bOneShotDone = true;
		}

		if (stepsDone > stepCount) {
			stepsDone = 0;
		}
	}

	void doResetTrigger() {
		selectedIn = bResetToFirstStep ? 0 : -1;
		stepsDone = 0;
		bOneShotDone = false;
		bLastOneShotValue = bOneShot;
		bLastResetToFirstStepValue = bResetToFirstStep;
		bResetMutex = true;
	};

	void onReset() override {
		if (bResetToFirstStep) {
			selectedIn = 0;
		} else {
			inChannelCount = 0;

			selectedIn = -1;
		}
		stepCount = superSwitches::kMaxSteps;

		params[PARAM_STEPS].setValue(superSwitches::kMaxSteps);
		params[PARAM_RESET_TO_FIRST_STEP].setValue(bResetToFirstStep);
		bStepsMutex = false;
		bResetMutex = false;

		for (int in = 0; in < superSwitches::kMaxSteps; ++in) {
			params[PARAM_STEP1 + in].setValue(0);
		}

		if (selectedIn == 0) {
			params[PARAM_STEP1].setValue(1);
		}
	}

	void onRandomize() override {
		stepCount = pcgRng(superSwitches::kMaxSteps) + 1;
		selectedIn = pcgRng(stepCount);
		params[PARAM_STEPS].setValue(stepCount);
	}

	void onAdd(const AddEvent& e) override {
		jitteredLightsFrequency = kLightsFrequency + (getId() % kLightsFrequency);
		lightsDivider.setDivision(jitteredLightsFrequency);
	}

#ifndef METAMODULE
	void handleExpanderInput(const int stepNum) {
		int currentIn = Manus::INPUT_STEP_1 + stepNum;
		if (manusExpander->getInput(currentIn).isConnected() && stepNum < stepCount &&
		    (!bOneShot || !bOneShotDone) &&
		    stDirectSteps[stepNum].process(manusExpander->getInput(currentIn).getVoltage())) {
			selectedIn = stepNum;
		}
	}

	void setExpanderLights(const float sampleTime) {
		bool bLightActive;
		int currentLight;
		for (int step = 0; step < superSwitches::kMaxSteps; ++step) {
			currentLight = Manus::LIGHT_STEP_1_RIGHT + step;
			bLightActive = step < stepCount;
			manusExpander->getLight(currentLight)
			    .setBrightnessSmooth(bLightActive * kSanguineButtonLightValue, sampleTime);
		}
	}

	void onBypass(const BypassEvent& e) override {
		if (bHasExpander) {
			manusExpander->getLight(Manus::LIGHT_MASTER_MODULE_RIGHT).setBrightness(0.f);
		}
		Module::onBypass(e);
	}

	void onUnBypass(const UnBypassEvent& e) override {
		if (bHasExpander) {
			manusExpander->getLight(Manus::LIGHT_MASTER_MODULE_RIGHT)
			    .setBrightness(kSanguineButtonLightValue);
		}
		Module::onUnBypass(e);
	}

	void onExpanderChange(const ExpanderChangeEvent& e) override {
		if (e.side == 0) {
			Module* leftModule = getLeftExpander().module;

			bHasExpander =
			    (leftModule && leftModule->getModel() == modelManus && !leftModule->isBypassed());

			if (bHasExpander) {
				manusExpander = dynamic_cast<Manus*>(leftModule);
			}
		}
	}
#endif

	json_t* dataToJson() override {
		json_t* rootJ = SanguineModule::dataToJson();

		setJsonBoolean(rootJ, "noRepeats", bNoRepeats);
		setJsonBoolean(rootJ, "resetToFirstStep", bResetToFirstStep);
		setJsonBoolean(rootJ, "oneShot", bOneShot);

		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		SanguineModule::dataFromJson(rootJ);

		getJsonBoolean(rootJ, "noRepeats", bNoRepeats);

		getJsonBoolean(rootJ, "resetToFirstStep", bResetToFirstStep);

		bLastResetToFirstStepValue = bResetToFirstStep;
		if (!bResetToFirstStep) {
			selectedIn = -1;
		} else {
			selectedIn = 0;
		}

		getJsonBoolean(rootJ, "oneShot", bOneShot);
		params[PARAM_ONE_SHOT].setValue(bOneShot);

		if (bOneShot && bOneShot != bLastOneShotValue) {
			bOneShotDone = false;
		}
		bLastOneShotValue = bOneShot;
	}
};

struct SuperSwitch81Widget : SanguineModuleWidget {
	explicit SuperSwitch81Widget(SuperSwitch81* module) {
		setModule(module);

		moduleName = "switch8-1";
		panelSize = sanguineThemes::SIZE_13;
		backplateColor = sanguineThemes::PLATE_PURPLE;
		bFaceplateSuffix = false;

		makePanel();

		addScrews(SCREW_ALL);

		// TODO: Main module should handle cable detection options.
		// TODO: possible problem here: this expander can work with modules on
		// either side at the same time...
		bShowSanguineOptions = false;

#ifndef METAMODULE
		addChild(createLightCentered<SmallLight<OrangeLight>>(
		    millimetersToPixelsVec(2.6f, 5.573f), module, SuperSwitch81::LIGHT_EXPANDER));
#endif

		addParam(createParamCentered<BefacoTinyKnobRed>(
		    millimetersToPixelsVec(56.197, 18.272), module, SuperSwitch81::PARAM_STEPS));
		addInput(createInputCentered<BananutBlack>(
		    millimetersToPixelsVec(56.197, 32.461), module, SuperSwitch81::INPUT_STEPS));

		float currentY = 23.904f;
		float deltaY = 13.129f;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN1));
		currentY += deltaY;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN2));
		currentY += deltaY;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN3));
		currentY += deltaY;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN4));
		currentY += deltaY;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN5));
		currentY += deltaY;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN6));
		currentY += deltaY;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN7));
		currentY += deltaY;
		addInput(createInputCentered<BananutGreenPoly>(
		    millimetersToPixelsVec(6.153, currentY), module, SuperSwitch81::INPUT_IN8));

#ifndef METAMODULE
		currentY = 20.104f;

		addParam(createParam<SeqStep1Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP1));
		currentY += deltaY;

		addParam(createParam<SeqStep2Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP2));
		currentY += deltaY;

		addParam(createParam<SeqStep3Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP3));
		currentY += deltaY;

		addParam(createParam<SeqStep4Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP4));
		currentY += deltaY;

		addParam(createParam<SeqStep5Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP5));
		currentY += deltaY;

		addParam(createParam<SeqStep6Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP6));
		currentY += deltaY;

		addParam(createParam<SeqStep7Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP7));
		currentY += deltaY;

		addParam(createParam<SeqStep8Big>(
		    millimetersToPixelsVec(18.763, currentY), module, SuperSwitch81::PARAM_STEP8));

		addParam(createParam<SeqButtonNoRepeatsSmall>(
		    millimetersToPixelsVec(33.4, 43.085f), module, SuperSwitch81::PARAM_NO_REPEATS));
		addParam(createParam<SeqButtonOneShotSmall>(
		    millimetersToPixelsVec(46.3, 43.085f), module, SuperSwitch81::PARAM_ONE_SHOT));
		addParam(createParam<SeqButtonResetToOne>(millimetersToPixelsVec(59.2, 43.085f), module,
		    SuperSwitch81::PARAM_RESET_TO_FIRST_STEP));

		addParam(createParamCentered<SeqButtonUp>(
		    millimetersToPixelsVec(40.692, 55.292), module, SuperSwitch81::PARAM_INCREASE));
		addParam(createParamCentered<SeqButtonDown>(
		    millimetersToPixelsVec(40.692, 69.922), module, SuperSwitch81::PARAM_DECREASE));
		addParam(createParamCentered<SeqButtonRandom>(
		    millimetersToPixelsVec(40.692, 84.553), module, SuperSwitch81::PARAM_RANDOM));
		addParam(createParamCentered<SeqButtonReset>(
		    millimetersToPixelsVec(40.692, 99.184), module, SuperSwitch81::PARAM_RESET));
#else
		currentY = 23.904f;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP1,
		    SuperSwitch81::LIGHT_STEP_1));
		currentY += deltaY;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP2,
		    SuperSwitch81::LIGHT_STEP_2));
		currentY += deltaY;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP3,
		    SuperSwitch81::LIGHT_STEP_3));
		currentY += deltaY;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP4,
		    SuperSwitch81::LIGHT_STEP_4));
		currentY += deltaY;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP5,
		    SuperSwitch81::LIGHT_STEP_5));
		currentY += deltaY;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP6,
		    SuperSwitch81::LIGHT_STEP_6));
		currentY += deltaY;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP7,
		    SuperSwitch81::LIGHT_STEP_7));
		currentY += deltaY;

		addParam(createLightParamCentered<VCVLightButton<MediumSimpleLight<GreenRedLight>>>(
		    millimetersToPixelsVec(21.231, currentY), module, SuperSwitch81::PARAM_STEP8,
		    SuperSwitch81::LIGHT_STEP_8));

		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(
		    millimetersToPixelsVec(61.063, 43.985), module,
		    SuperSwitch81::PARAM_RESET_TO_FIRST_STEP, SuperSwitch81::LIGHT_RESET_TO_FIRST_STEP));

		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<RedLight>>>(
		    millimetersToPixelsVec(48.196, 43.985), module, SuperSwitch81::PARAM_ONE_SHOT,
		    SuperSwitch81::LIGHT_ONE_SHOT));

		addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<PurpleLight>>>(
		    millimetersToPixelsVec(35.329, 43.985), module, SuperSwitch81::PARAM_NO_REPEATS,
		    SuperSwitch81::LIGHT_NO_REPEATS));

		addParam(createParamCentered<VCVButton>(
		    millimetersToPixelsVec(37.807, 55.291), module, SuperSwitch81::PARAM_INCREASE));
		addParam(createParamCentered<VCVButton>(
		    millimetersToPixelsVec(37.807, 69.922), module, SuperSwitch81::PARAM_DECREASE));
		addParam(createParamCentered<VCVButton>(
		    millimetersToPixelsVec(37.807, 84.553), module, SuperSwitch81::PARAM_RANDOM));
		addParam(createParamCentered<VCVButton>(
		    millimetersToPixelsVec(37.807, 99.184), module, SuperSwitch81::PARAM_RESET));
#endif

		currentY = 55.291f;
		deltaY = 14.631f;
		addInput(createInputCentered<BananutPurple>(
		    millimetersToPixelsVec(59.553, currentY), module, SuperSwitch81::INPUT_INCREASE));
		currentY += deltaY;
		addInput(createInputCentered<BananutPurple>(
		    millimetersToPixelsVec(59.553, currentY), module, SuperSwitch81::INPUT_DECREASE));
		currentY += deltaY;
		addInput(createInputCentered<BananutPurple>(
		    millimetersToPixelsVec(59.553, currentY), module, SuperSwitch81::INPUT_RANDOM));
		currentY += deltaY;
		addInput(createInputCentered<BananutPurple>(
		    millimetersToPixelsVec(59.553, currentY), module, SuperSwitch81::INPUT_RESET));

		addOutput(createOutputCentered<BananutRedPoly>(
		    millimetersToPixelsVec(55.803, 116.012), module, SuperSwitch81::OUTPUT_OUT));

		FramebufferWidget* switchFrameBuffer = new FramebufferWidget();
		addChild(switchFrameBuffer);

		SanguineLedNumberDisplay* display = new SanguineLedNumberDisplay(2, module, 39.397, 21.472);
		switchFrameBuffer->addChild(display);
		display->fallbackNumber = superSwitches::kMaxSteps;

		if (module) {
			display->values.numberValue = (&module->stepCount);
		}

#ifndef METAMODULE
		SanguineStaticRGBLight* stepsLight = new SanguineStaticRGBLight(
		    module, "res/seqs/light_steps.svg", 39.026, 34.372, true, kSanguineBlueLight);
		addChild(stepsLight);

		SanguinePolyInputLight* inLight = new SanguinePolyInputLight(module, 13.041, 15.714);
		addChild(inLight);

		SanguinePolyOutputLight* outLight = new SanguinePolyOutputLight(module, 55.803, 108.311);
		addChild(outLight);

		SanguineShapedLight* bloodLogo =
		    new SanguineShapedLight(module, "res/blood_glowy_small.svg", 35.585, 112.707);
		addChild(bloodLogo);
#endif
	}

#ifndef METAMODULE
	void appendContextMenu(Menu* menu) override {
		SanguineModuleWidget::appendContextMenu(menu);

		SuperSwitch81* superSwitch81 = dynamic_cast<SuperSwitch81*>(this->module);

		menu->addChild(new MenuSeparator());
		const Module* expander = superSwitch81->leftExpander.module;
		if (expander && expander->model == modelManus) {
			menu->addChild(createMenuLabel("Manus expander already connected"));
		} else {
			menu->addChild(createMenuItem("Add Manus expander", "", [=]() {
				superSwitch81->addExpander(modelManus, this, SanguineModule::EXPANDER_LEFT);
			}));
		}
	}
#endif
};

Model* modelSuperSwitch81 =
    createModel<SuperSwitch81, SuperSwitch81Widget>("Sanguine-SuperSwitch81");