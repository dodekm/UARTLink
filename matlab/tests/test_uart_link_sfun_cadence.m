function tests = test_uart_link_sfun_cadence()
%TEST_UART_LINK_SFUN_CADENCE Verify UART S-function scheduling offline.

tests = functiontests(localfunctions);
end

function setupOnce(testCase)
matlabDirectory = fileparts(fileparts(mfilename('fullpath')));
testCase.TestData.originalPath = path;
testCase.TestData.originalDirectory = pwd;

workDirectory = tempname;
mkdir(workDirectory);
testCase.TestData.workDirectory = workDirectory;
settings = Simulink.fileGenControl('getConfig');
testCase.TestData.fileGenSettings = struct( ...
    'CacheFolder', settings.CacheFolder, ...
    'CodeGenFolder', settings.CodeGenFolder);
Simulink.fileGenControl('set', ...
    'CacheFolder', fullfile(workDirectory, 'cache'), ...
    'CodeGenFolder', fullfile(workDirectory, 'codegen'), ...
    'createDir', true);
cd(workDirectory);
addpath(matlabDirectory);

testCase.assertEqual(exist('uart_link_read_sfun', 'file'), 3, ...
    'Build the canonical uart_link_read_sfun MEX before running this test.');
testCase.assertEqual(exist('uart_link_write_sfun', 'file'), 3, ...
    'Build the canonical uart_link_write_sfun MEX before running this test.');

fixtureDirectory = tempname;
mkdir(fixtureDirectory);
testCase.TestData.fixtureDirectory = fixtureDirectory;

fixturePath = fullfile(fileparts(mfilename('fullpath')), ...
    'mock_uart_link_gateway.m');
fixtureText = fileread(fixturePath);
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
    Simulink.fileGenControl('set', ...
        'CacheFolder', settings.CacheFolder, ...
        'CodeGenFolder', settings.CodeGenFolder, ...
        'createDir', true);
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

function testGeneratedLibraryWithExplicitPeriod(testCase)
calls = runGeneratedLibrary(testCase, '0.2', 1);
verifyCalls(testCase, calls, [3 4], ["read" "write"], 4, 1);
end

function testGeneratedLibraryWithInheritedPeriod(testCase)
calls = runGeneratedLibrary(testCase, '-1', 1);
verifyCalls(testCase, calls, [3 4], ["read" "write"], 7, 1);
end

function testGeneratedLibraryWithMaximumWidth(testCase)
calls = runGeneratedLibrary(testCase, '0.2', 63);
verifyCalls(testCase, calls, [3 4], ["read" "write"], 4, 63);
end

function calls = runGeneratedLibrary(testCase, period, width)
testCase.assertEqual(which('uart_link_mex'), testCase.TestData.gatewayPath);
uart_link_mex('mock-reset');

libraryDirectory = tempname(testCase.TestData.workDirectory);
mkdir(libraryDirectory);
libraryPath = create_uartlink_simulink_library(libraryDirectory);
load_system(libraryPath);
testCase.addTeardown(@closeModel, 'UARTLinkSimulink');
model = 'uartlink_masked_cadence_test';
new_system(model);
testCase.addTeardown(@closeModel, model);
set_param(model, 'Solver', 'ode4', 'SolverType', 'Fixed-step', ...
    'FixedStep', '0.1', 'StopTime', '0.6');
add_block('UARTLinkSimulink/UARTLink Read', [model '/Read'], ...
    'connection_token', 'uint64(0)', 'stream_id', '3', ...
    'element_count', num2str(width), 'sample_period', period);
add_block('UARTLinkSimulink/UARTLink Write', [model '/Write'], ...
    'connection_token', 'uint64(0)', 'stream_id', '4', ...
    'element_count', num2str(width), 'sample_period', period);
add_block('simulink/Signal Attributes/Data Type Conversion', [model '/Double'], ...
    'OutDataTypeStr', 'double');
add_block('simulink/Continuous/Integrator', [model '/State']);
add_block('simulink/Signal Attributes/Data Type Conversion', [model '/Single'], ...
    'OutDataTypeStr', 'single');
add_block('simulink/Sinks/Terminator', [model '/Timestamp']);
add_line(model, 'Read/1', 'Double/1');
add_line(model, 'Read/2', 'Timestamp/1');
add_line(model, 'Double/1', 'State/1');
add_line(model, 'State/1', 'Single/1');
add_line(model, 'Single/1', 'Write/1');

sim(model);
calls = uart_link_mex('mock-calls');
end

function closeModel(model)
if bdIsLoaded(model)
    close_system(model, 0);
end
end

function verifyCalls(testCase, calls, streamIds, commands, expectedCount, width)
testCase.verifyEqual(numel(calls), numel(streamIds) * expectedCount, ...
    'Unexpected number of gateway calls; solver stages may be transferring.');
for blockIndex = 1:numel(streamIds)
    blockCalls = calls([calls.StreamId] == streamIds(blockIndex) & ...
        [calls.Command] == commands(blockIndex));
    testCase.verifyEqual(numel(blockCalls), expectedCount);
    testCase.verifyTrue(all(arrayfun(@(call) isa(call.Token, 'uint64') && ...
        isscalar(call.Token) && call.Token == uint64(0), blockCalls)));
    testCase.verifyTrue(all(arrayfun(@(call) ...
        strcmp(call.PayloadClass, 'single') && ...
        isequal(call.PayloadSize, [width 1]), blockCalls)));
end
end

function removeFixture(fixtureDirectory)
if isfolder(fixtureDirectory)
    rmdir(fixtureDirectory, 's');
end
end
