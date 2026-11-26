#define S_FUNCTION_NAME uart_link_read_sfun
#define S_FUNCTION_LEVEL 2

#include "simstruc.h"

#include <cstring>

#include "uart_link_sfun_common.hpp"

namespace sfun = uartlink::simulink;

#define MDL_CHECK_PARAMETERS
static void mdlCheckParameters(SimStruct* simulation) {
    (void)sfun::parametersValid(simulation);
}

static void mdlInitializeSizes(SimStruct* simulation) {
    if (!sfun::initializeParameters(simulation)) {
        return;
    }

    ssSetNumContStates(simulation, 0);
    ssSetNumDiscStates(simulation, 0);
    if (!ssSetNumInputPorts(simulation, 0)) {
        return;
    }
    if (!ssSetNumOutputPorts(simulation, 2)) {
        return;
    }

    const int_T element_count = static_cast<int_T>(
        mxGetScalar(ssGetSFcnParam(simulation, sfun::kElementCount)));
    ssSetOutputPortWidth(simulation, 0, element_count);
    ssSetOutputPortDataType(simulation, 0, SS_SINGLE);
    ssSetOutputPortWidth(simulation, 1, 1);
    ssSetOutputPortDataType(simulation, 1, SS_DOUBLE);

    ssSetNumSampleTimes(simulation, 1);
    ssSetOptions(simulation, 0);
}

static void mdlInitializeSampleTimes(SimStruct* simulation) {
    sfun::initializeSampleTime(simulation);
}

static void mdlOutputs(SimStruct* simulation, int_T task_id) {
    if (!sfun::shouldTransfer(simulation, task_id)) {
        return;
    }

    mxArray* inputs[4] = {
        mxCreateString("read"),
        mxDuplicateArray(ssGetSFcnParam(simulation, sfun::kToken)),
        mxDuplicateArray(ssGetSFcnParam(simulation, sfun::kStreamId)),
        mxDuplicateArray(ssGetSFcnParam(simulation, sfun::kElementCount))};
    if (inputs[0] == nullptr || inputs[1] == nullptr || inputs[2] == nullptr ||
        inputs[3] == nullptr) {
        sfun::destroyArrays(inputs, 4U);
        ssSetErrorStatus(simulation, "Could not allocate UARTLink call arguments.");
        return;
    }

    mxArray* outputs[2] = {nullptr, nullptr};
    mxArray* exception = mexCallMATLABWithTrap(2, outputs, 4, inputs, "uart_link_mex");
    sfun::destroyArrays(inputs, 4U);
    if (exception != nullptr) {
        mxDestroyArray(exception);
        if (outputs[0] != nullptr) {
            mxDestroyArray(outputs[0]);
        }
        if (outputs[1] != nullptr) {
            mxDestroyArray(outputs[1]);
        }
        ssSetErrorStatus(simulation, "UARTLink read failed.");
        return;
    }

    const size_t expected =
        static_cast<size_t>(mxGetScalar(ssGetSFcnParam(simulation, sfun::kElementCount)));
    if (outputs[0] == nullptr || !mxIsSingle(outputs[0]) || mxIsComplex(outputs[0]) ||
        mxGetNumberOfElements(outputs[0]) != expected || outputs[1] == nullptr ||
        !mxIsDouble(outputs[1]) || mxGetNumberOfElements(outputs[1]) != 1U) {
        if (outputs[0] != nullptr) {
            mxDestroyArray(outputs[0]);
        }
        if (outputs[1] != nullptr) {
            mxDestroyArray(outputs[1]);
        }
        ssSetErrorStatus(simulation, "UARTLink returned an invalid read result.");
        return;
    }

    real32_T* values = static_cast<real32_T*>(ssGetOutputPortSignal(simulation, 0));
    real_T* timestamp = static_cast<real_T*>(ssGetOutputPortSignal(simulation, 1));
    if (expected != 0U) {
        std::memcpy(values, mxGetSingles(outputs[0]), expected * sizeof(real32_T));
    }
    timestamp[0] = mxGetScalar(outputs[1]);
    mxDestroyArray(outputs[0]);
    mxDestroyArray(outputs[1]);
}

static void mdlTerminate(SimStruct* simulation) {
    UNUSED_ARG(simulation);
}

#ifdef MATLAB_MEX_FILE
#include "simulink.c"
#else
#include "cg_sfun.h"
#endif
