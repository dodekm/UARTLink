function tests = test_uart_link_build()
%TEST_UART_LINK_BUILD Verify staged, isolated MEX builds and publication.

tests = functiontests(localfunctions);
end

function setupOnce(testCase)
matlabDirectory = fileparts(fileparts(mfilename('fullpath')));
testCase.TestData.matlabDirectory = matlabDirectory;
testCase.TestData.originalPath = path;
testCase.TestData.originalDirectory = pwd;
testCase.TestData.workDirectory = tempname;
mkdir(testCase.TestData.workDirectory);
addpath(matlabDirectory, '-begin');
end

function teardownOnce(testCase)
path(testCase.TestData.originalPath);
cd(testCase.TestData.originalDirectory);
if isfolder(testCase.TestData.workDirectory)
    rmdir(testCase.TestData.workDirectory, 's');
end
end

function testLockedArtifactLeavesEveryDestinationUntouched(testCase)
assumeBuildAvailable(testCase);
outputDirectory = fullfile(testCase.TestData.workDirectory, 'locked-output');
mkdir(outputDirectory);
artifactNames = buildArtifactNames();
sentinels = cell(size(artifactNames));
for index = 1:numel(artifactNames)
    sentinels{index} = sprintf('original-artifact-%d', index);
    writeText(fullfile(outputDirectory, artifactNames{index}), sentinels{index});
end

lockedPath = fullfile(outputDirectory, artifactNames{2});
lock = System.IO.File.Open(lockedPath, System.IO.FileMode.Open, ...
    System.IO.FileAccess.ReadWrite, System.IO.FileShare.None);
lockCleanup = onCleanup(@() lock.Dispose());
testCase.verifyError(@() build_uart_link(RunTests=false, ...
    OutputDirectory=string(outputDirectory)), 'uartlink:LockedArtifact');
clear lockCleanup;

for index = 1:numel(artifactNames)
    actual = fileread(fullfile(outputDirectory, artifactNames{index}));
    testCase.verifyEqual(actual, sentinels{index});
end
end

function testSuccessfulBuildPublishesToAlternativeDirectory(testCase)
assumeBuildAvailable(testCase);
originalDirectory = pwd;
testCase.addTeardown(@cd, originalDirectory);
cd(testCase.TestData.workDirectory);
outputDirectory = 'alternative-output';
mkdir(outputDirectory);

build_uart_link(OutputDirectory=string(outputDirectory));

artifactNames = buildArtifactNames();
for index = 1:numel(artifactNames)
    testCase.verifyTrue(isfile(fullfile(outputDirectory, artifactNames{index})), ...
        'A successfully built artifact was not published to OutputDirectory.');
end
testCase.verifyFalse(isfile(fullfile(outputDirectory, '.uartlink-build.lock')));
end

function testPublishFailureRestoresPreviousArtifactSet(testCase)
assumeBuildAvailable(testCase);
outputDirectory = fullfile(testCase.TestData.workDirectory, 'rollback-output');
mkdir(outputDirectory);
artifactNames = buildArtifactNames();

% Publish the first two artifacts before the third collides with a directory.
% The first artifact existed before this build and the second is new.
previousPath = fullfile(outputDirectory, artifactNames{1});
writeText(previousPath, 'previous-gateway');
collisionPath = fullfile(outputDirectory, artifactNames{3});
mkdir(collisionPath);
sentinel = fullfile(collisionPath, 'keep.txt');
writeText(sentinel, 'existing-directory');
unreachedPath = fullfile(outputDirectory, artifactNames{4});
writeText(unreachedPath, 'previous-test-mex');

testCase.verifyError(@() build_uart_link(RunTests=false, ...
    OutputDirectory=string(outputDirectory)), 'uartlink:PublishFailed');
testCase.verifyEqual(fileread(previousPath), 'previous-gateway');
testCase.verifyFalse(isfile(fullfile(outputDirectory, artifactNames{2})));
testCase.verifyEqual(fileread(sentinel), 'existing-directory');
testCase.verifyFalse(isfile(fullfile(collisionPath, artifactNames{3})));
testCase.verifyEqual(fileread(unreachedPath), 'previous-test-mex');
testCase.verifyFalse(isfile(fullfile(outputDirectory, '.uartlink-build.lock')));
end

function testSecondPublisherCannotChangeArtifacts(testCase)
assumeBuildAvailable(testCase);
outputDirectory = fullfile(testCase.TestData.workDirectory, 'concurrent-output');
mkdir(outputDirectory);
artifactNames = buildArtifactNames();
existingPath = fullfile(outputDirectory, artifactNames{1});
writeText(existingPath, 'existing-gateway');
lockPath = fullfile(outputDirectory, '.uartlink-build.lock');
lock = System.IO.File.Open(lockPath, System.IO.FileMode.CreateNew, ...
    System.IO.FileAccess.ReadWrite, System.IO.FileShare.None);
lockCleanup = onCleanup(@() lock.Dispose());
testCase.verifyError(@() build_uart_link(RunTests=false, ...
    OutputDirectory=string(outputDirectory)), 'uartlink:OutputDirectoryLocked');
clear lockCleanup;
testCase.verifyEqual(fileread(existingPath), 'existing-gateway');
testCase.verifyFalse(any(cellfun(@(p) isfile(fullfile(outputDirectory, p)), artifactNames(2:end))));
end

function assumeBuildAvailable(testCase)
testCase.assumeTrue(ispc, ...
    'The supplied UARTLink MEX transport currently targets Windows.');
testCase.assumeFalse(isempty(mex.getCompilerConfigurations('C++', 'Selected')), ...
    'A supported MATLAB C++ compiler must be configured to run build tests.');
end

function names = buildArtifactNames()
names = { ...
    ['uart_link_mex.' mexext], ...
    ['uart_link_read_sfun.' mexext], ...
    ['uart_link_write_sfun.' mexext], ...
    ['uart_link_tests_mex.' mexext]};
end

function writeText(filePath, value)
file = fopen(filePath, 'w');
assert(file ~= -1, 'Could not create locked destination fixture.');
cleanup = onCleanup(@() fclose(file));
fwrite(file, value, 'char');
clear cleanup;
end
