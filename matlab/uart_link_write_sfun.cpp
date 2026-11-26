#define S_FUNCTION_NAME uart_link_write_sfun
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
    if (!ssSetNumInputPorts(simulation, 1)) {
        return;
    }
    const int_T element_count = static_cast<int_T>(
        mxGetScalar(ssGetSFcnParam(simulation, sfun::kElementCount)));
    ssSetInputPortWidth(simulation, 0, element_count);
    ssSetInputPortDataType(simulation, 0, SS_SINGLE);
    ssSetInputPortDirectFeedThrough(simulation, 0, 1);
    ssSetInputPortRequiredContiguous(simulation, 0, 1);

    if (!ssSetNumOutputPorts(simulation, 0)) {
        return;
    }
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

    const size_t element_count =
        static_cast<size_t>(mxGetScalar(ssGetSFcnParam(simulation, sfun::kElementCount)));
    mxArray* values = mxCreateNumericMatrix(element_count, 1U, mxSINGLE_CLASS, mxREAL);
    if (values == nullptr) {
        ssSetErrorStatus(simulation, "Could not allocate the UARTLink write payload.");
        return;
    }
    if (element_count != 0U) {
        const real32_T* input =
            static_cast<const real32_T*>(ssGetInputPortSignal(simulation, 0));
        std::memcpy(mxGetSingles(values), input, element_count * sizeof(real32_T));
    }

    mxArray* inputs[4] = {
        mxCreateString("write"),
        mxDuplicateArray(ssGetSFcnParam(simulation, sfun::kToken)),
        mxDuplicateArray(ssGetSFcnParam(simulation, sfun::kStreamId)),
        values};
    if (inputs[0] == nullptr || inputs[1] == nullptr || inputs[2] == nullptr) {
        sfun::destroyArrays(inputs, 4U);
        ssSetErrorStatus(simulation, "Could not allocate UARTLink call arguments.");
        return;
    }

    mxArray* exception = mexCallMATLABWithTrap(0, nullptr, 4, inputs, "uart_link_mex");
    sfun::destroyArrays(inputs, 4U);
    if (exception != nullptr) {
        mxDestroyArray(exception);
        ssSetErrorStatus(simulation, "UARTLink write failed.");
    }
}

static void mdlTerminate(SimStruct* simulation) {
    UNUSED_ARG(simulation);
}

#ifdef MATLAB_MEX_FILE
#include "simulink.c"
#else
#include "cg_sfun.h"
#endif
