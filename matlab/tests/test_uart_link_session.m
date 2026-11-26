function tests = test_uart_link_session()
%TEST_UART_LINK_SESSION Test the native session with a local serial peer.
%   Run this suite in a fresh MATLAB process with a configured C++ compiler.

tests = functiontests(localfunctions);
end

function setupOnce(testCase)
[~, loadedMex] = inmem('-completenames');
if any(contains(string(loadedMex), 'uart_link_mex', IgnoreCase=true))
    testCase.assertFalse(mislocked('uart_link_mex'), ...
        'Close UARTLink sessions or run the tests in a fresh MATLAB process.');
    clearLoopbackMex();
end
testCase.assertTrue(ispc, 'This fixture builds the Windows MEX gateway.');

testDirectory = fileparts(mfilename('fullpath'));
matlabDirectory = fileparts(testDirectory);
projectDirectory = fileparts(matlabDirectory);
sourceDirectory = fullfile(projectDirectory, 'src');
windowsDirectory = fullfile(projectDirectory, 'platform', 'windows');
testCase.applyFixture(matlab.unittest.fixtures.PathFixture(matlabDirectory));
temporaryFolder = testCase.applyFixture(matlab.unittest.fixtures.TemporaryFolderFixture);

compiler = mex.getCompilerConfigurations('C++', 'Selected');
testCase.assertNotEmpty(compiler, 'Select a MATLAB C++ compiler with mex -setup C++.');
if contains(lower(compiler.Manufacturer), 'microsoft')
    compilerFlags = 'CXXFLAGS=$CXXFLAGS /std:c++17 /W4 /EHsc /permissive-';
else
    compilerFlags = 'CXXFLAGS=$CXXFLAGS -std=c++17 -Wall -Wextra -Wpedantic';
end

mex('-R2018a', compilerFlags, ['-I' sourceDirectory], ['-I' windowsDirectory], ...
    '-outdir', temporaryFolder.Folder, '-output', 'uart_link_mex', ...
    fullfile(matlabDirectory, 'uart_link_mex.cpp'), ...
    fullfile(sourceDirectory, 'uartlink.cpp'), ...
    fullfile(testDirectory, 'fixtures', 'loopback_serial_port.cpp'));

testCase.addTeardown(@cd, pwd);
cd(temporaryFolder.Folder);
testCase.addTeardown(@clearLoopbackMex);
rehash;
testCase.TestData.gateway = fullfile(temporaryFolder.Folder, ['uart_link_mex.' mexext]);
end

function setup(testCase)
testCase.assertEqual(which('uart_link_mex'), testCase.TestData.gateway, ...
    'The loopback MEX must resolve before exercising any connection.');
end

function testTransferTypesAndLengths(testCase)
link = openLink(testCase, 940);
command = [1.25, 5; -2, 8];
link.write(3, command);
[payload, timestamp] = link.read(3, numel(command));
testCase.verifyEqual(payload, single(command(:)));
testCase.verifyEqual(timestamp, 2.5);
testCase.verifyError(@() link.write(3, sparse(command)), 'uartlink:InvalidPayload');
testCase.verifyEqual(link.read(3, numel(command)), single(command(:)));

maximum = single(-31:31);
link.write(15, maximum);
testCase.verifyEqual(link.read(15, 63), maximum(:));

link.write(0, zeros(0, 1, 'single'));
[payload, timestamp] = link.read(0, 0);
testCase.verifyEqual(payload, zeros(0, 1, 'single'));
testCase.verifyEqual(timestamp, 2.5);
end

function testSessionIsolationAndClose(testCase)
first = openLink(testCase, 940);
second = openLink(testCase, 941);
testCase.verifyNotEqual(first.Token, second.Token);
testCase.verifyTrue(mislocked('uart_link_mex'));
first.write(1, 16.5);
second.write(1, -42.5);
testCase.verifyEqual(first.read(1, 1), single(16.5));
testCase.verifyEqual(second.read(1, 1), single(-42.5));

firstToken = first.Token;
first.close();
testCase.verifyEqual(first.Token, uint64(0));
testCase.verifyFalse(uart_link_mex('isvalid', firstToken));
testCase.verifyError(@() first.read(1, 1), 'uartlink:ClosedConnection');
testCase.verifyTrue(mislocked('uart_link_mex'));

secondToken = second.Token;
delete(second);
testCase.verifyFalse(uart_link_mex('isvalid', secondToken));
testCase.verifyFalse(mislocked('uart_link_mex'));
end

function testOpenAndTransferFailure(testCase)
testCase.verifyError(@() uartlink.Connection(942, 250000), 'uartlink:TransferFailed');
testCase.verifyFalse(mislocked('uart_link_mex'));
link = openLink(testCase, 940);
testCase.verifyError(@() link.read(14, 1), 'uartlink:TransferFailed');
testCase.verifyTrue(link.isOpen());
link.close();
testCase.verifyFalse(mislocked('uart_link_mex'));
end

function testTokenAcrossReload(testCase)
first = openLink(testCase, 940);
firstToken = first.Token;
first.close();
testCase.assertFalse(mislocked('uart_link_mex'));
clearLoopbackMex();
testCase.assertEqual(which('uart_link_mex'), testCase.TestData.gateway);

second = openLink(testCase, 940);
testCase.verifyNotEqual(firstToken, second.Token);
testCase.verifyFalse(uart_link_mex('isvalid', firstToken));
testCase.verifyTrue(second.isOpen());
end

function link = openLink(testCase, port)
link = uartlink.Connection(port, 250000);
testCase.addTeardown(@deleteIfValid, link);
end

function deleteIfValid(link)
if isvalid(link)
    delete(link);
end
end

function clearLoopbackMex()
clear('uart_link_mex');
end
