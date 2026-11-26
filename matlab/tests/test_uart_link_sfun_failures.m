function tests = test_uart_link_sfun_failures()
%TEST_UART_LINK_SFUN_FAILURES Verify S-function diagnostics and safe publishing.

tests = functiontests(localfunctions);
end

function setupOnce(testCase)
matlabDirectory = fileparts(fileparts(mfilename('fullpath')));
testCase.TestData.matlabDirectory = matlabDirectory;
testCase.TestData.originalPath = path;
testCase.TestData.originalDirectory = pwd;
testCase.TestData.workDirectory = tempname;
mkdir(testCase.TestData.workDirectory);
testCase.TestData.fileGenSettings = Simulink.fileGenControl('getConfig');
Simulink.fileGenControl('set', ...
    'CacheFolder', fullfile(testCase.TestData.workDirectory, 'cache'), ...
    'CodeGenFolder', fullfile(testCase.TestData.workDirectory, 'codegen'), ...
    'createDir', true);
cd(testCase.TestData.workDirectory);
addpath(matlabDirectory);

testCase.assertEqual(exist('uart_link_read_sfun', 'file'), 3, ...
    'Build the canonical uart_link_read_sfun MEX before running this test.');
testCase.assertEqual(exist('uart_link_write_sfun', 'file'), 3, ...
    'Build the canonical uart_link_write_sfun MEX before running this test.');

fixtureDirectory = tempname;
mkdir(fixtureDirectory);
testCase.TestData.fixtureDirectory = fixtureDirectory;
fixtureText = fileread(fullfile(fileparts(mfilename('fullpath')), ...
    'mock_uart_link_gateway.m'));
fixtureText = strrep(fixtureText, ...
    'function varargout = mock_uart_link_gateway(varargin)', ...
    'function varargout = uart_link_mex(varargin)');
gatewayPath = fullfile(fixtureDirectory, 'uart_link_mex.m');
file = fopen(gatewayPath, 'w');
testCase.assertNotEqual(file, -1, 'Could not write the temporary gateway mock.');
fileCleanup = onCleanup(@() fclose(file));
fwrite(file, fixtureText, 'char');
clear fileCleanup;
addpath(fixtureDirectory, '-begin');
rehash;
testCase.TestData.gatewayPath = gatewayPath;
end

function teardownOnce(testCase)
clear uart_link_mex;
if isfield(testCase.TestData, 'fileGenSettings')
    settings = testCase.TestData.fileGenSettings;
    Simulink.fileGenControl('set', 'CacheFolder', settings.CacheFolder, ...
        'CodeGenFolder', settings.CodeGenFolder, 'createDir', true);
end
if isfield(testCase.TestData, 'originalPath')
    path(testCase.TestData.originalPath);
end
if isfield(testCase.TestData, 'originalDirectory')
    cd(testCase.TestData.originalDirectory);
end
if isfield(testCase.TestData, 'fixtureDirectory')
    removeFixture(testCase.TestData.fixtureDirectory);
end
if isfield(testCase.TestData, 'workDirectory')
    removeFixture(testCase.TestData.workDirectory);
end
end

function testInvalidExplicitSamplePeriodDiagnostic(testCase)
verifyRejectedParameters(testCase, 'uint64(0),1,1,0', ...
    'Sample period must be -1 (inherited) or a positive finite scalar in seconds.');
end

function testZeroElementCountDiagnostic(testCase)
verifyRejectedParameters(testCase, 'uint64(0),1,0,0.1', ...
    'Simulink element count must be an integer from 1 through 63.');
end

function verifyRejectedParameters(testCase, parameters, expectedText)
for functionName = ["uart_link_read_sfun", "uart_link_write_sfun"]
    modelName = char(matlab.lang.makeValidName("rejected_parameters_" + functionName));
    modelCleanup = onCleanup(@() closeModel(modelName));
    new_system(modelName);
    verifyDiagnostic(testCase, ...
        @() compileSFunction(modelName, functionName, parameters), expectedText);
    closeModel(modelName);
    clear modelCleanup;
end
end

function testReadGatewayFailureDiagnostic(testCase)
assertGateway(testCase);
uart_link_mex('mock-reset', 'read');
verifyGatewayFailure(testCase, 'uart_link_read_sfun', ...
    'UARTLink read failed.');
calls = uart_link_mex('mock-calls');
testCase.verifyEqual(string({calls.Command}), "read");
end

function testWriteGatewayFailureDiagnostic(testCase)
assertGateway(testCase);
uart_link_mex('mock-reset', 'write');
verifyGatewayFailure(testCase, 'uart_link_write_sfun', ...
    'UARTLink write failed.');
calls = uart_link_mex('mock-calls');
testCase.verifyEqual(string({calls.Command}), "write");
end

function testPublishFailureRetainsExistingDestination(testCase)
outputDirectory = fullfile(testCase.TestData.workDirectory, 'publish-target');
mkdir(outputDirectory);
destination = fullfile(outputDirectory, 'UARTLinkSimulink.slx');
sentinel = uint8('existing-library-must-survive');
file = fopen(destination, 'w');
testCase.assertNotEqual(file, -1);
fwrite(file, sentinel, 'uint8');
fclose(file);

% FileShare.None holds the existing destination against replacement on Windows.
lock = System.IO.File.Open(destination, System.IO.FileMode.Open, ...
    System.IO.FileAccess.ReadWrite, System.IO.FileShare.None);
lockCleanup = onCleanup(@() lock.Dispose());
testCase.verifyError(@() create_uartlink_simulink_library(outputDirectory), ...
    'uartlink:PublishFailed');
clear lockCleanup;
actual = fileread(destination);
testCase.verifyEqual(uint8(actual), sentinel);
end

function testLibraryDestinationCannotBeDirectory(testCase)
outputDirectory = testCase.TestData.workDirectory;
destination = fullfile(outputDirectory, 'UARTLinkSimulink.slx');
mkdir(destination);
testCase.verifyError(@() create_uartlink_simulink_library(outputDirectory), ...
    'uartlink:PublishFailed');
testCase.verifyTrue(isfolder(destination));
testCase.verifyFalse(isfile(fullfile(destination, 'UARTLinkSimulink.slx')));
end

function verifyGatewayFailure(testCase, functionName, expectedText)
modelName = ['gateway_failure_' functionName];
modelCleanup = onCleanup(@() closeModel(modelName));
new_system(modelName);
set_param(modelName, 'Solver', 'FixedStepDiscrete', ...
    'FixedStep', '0.1', 'StopTime', '0');
blockPath = [modelName '/S-Function'];
add_block('simulink/User-Defined Functions/S-Function', blockPath, ...
    'FunctionName', functionName, 'Parameters', 'uint64(0),1,1,0.1');
if strcmp(functionName, 'uart_link_write_sfun')
    add_block('simulink/Sources/Constant', [modelName '/Input'], ...
        'Value', 'single(0)');
    add_line(modelName, 'Input/1', 'S-Function/1');
end
verifyDiagnostic(testCase, @() sim(modelName), expectedText);
closeModel(modelName);
clear modelCleanup;
end

function assertGateway(testCase)
testCase.assertEqual(which('uart_link_mex'), testCase.TestData.gatewayPath, ...
    'The temporary gateway mock must win MATLAB name resolution.');
end

function verifyDiagnostic(testCase, operation, expectedText)
didThrow = false;
try
    operation();
catch exception
    didThrow = true;
    testCase.verifyTrue(contains(exception.message, expectedText), ...
        'Failure did not include the promised diagnostic text.');
end
testCase.verifyTrue(didThrow, 'Expected operation to fail with a diagnostic.');
end

function compileSFunction(modelName, functionName, parameters)
set_param(modelName, 'Solver', 'FixedStepDiscrete', 'StopTime', '0');
blockPath = [modelName '/S-Function'];
add_block('simulink/User-Defined Functions/S-Function', blockPath, ...
    'FunctionName', char(functionName), ...
    'Parameters', parameters);
if functionName == "uart_link_write_sfun"
    add_block('simulink/Sources/Constant', [modelName '/Input'], ...
        'Value', 'single(0)');
    add_line(modelName, 'Input/1', 'S-Function/1');
end
set_param(modelName, 'SimulationCommand', 'update');
end

function closeModel(modelName)
if bdIsLoaded(modelName)
    close_system(modelName, 0);
end
end

function removeFixture(directory)
if isfolder(directory)
    rmdir(directory, 's');
end
end
