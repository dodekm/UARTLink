function build_uart_link(options)
%BUILD_UART_LINK Build the UARTLink MEX gateway, S-functions, and tests.
%   BUILD_UART_LINK builds the UARTLink gateway, read/write S-functions, and
%   native test MEX, then runs the native tests. By default, outputs are
%   published to this function's directory.
%
%   BUILD_UART_LINK(RunTests=false) skips executing the native tests.
%   BUILD_UART_LINK(OutputDirectory=DIR) publishes to DIR after every target
%   builds successfully. Staging and publication occur on the same volume.
%   Publication allows one build writer per output directory.

arguments
    options.RunTests (1, 1) logical = true
    options.OutputDirectory (1, 1) string = ""
end

matlabRoot = fileparts(mfilename('fullpath'));
projectRoot = fileparts(matlabRoot);
if strlength(options.OutputDirectory) == 0
    outputDirectory = matlabRoot;
else
    outputDirectory = char(options.OutputDirectory);
end
if ~isfolder(outputDirectory)
    error('uartlink:OutputDirectoryNotFound', ...
        'Build output directory does not exist: %s', outputDirectory);
end
[resolved, directoryInfo] = fileattrib(outputDirectory);
if ~resolved
    error('uartlink:OutputDirectoryNotFound', ...
        'Cannot resolve build output directory: %s', outputDirectory);
end
outputDirectory = directoryInfo.Name;

if ~ispc
    error('uartlink:UnsupportedPlatform', ...
        'The supplied serial-port MEX transport currently targets Windows.');
end

compiler = mex.getCompilerConfigurations('C++', 'Selected');
if isempty(compiler)
    error('uartlink:MissingCompiler', ...
        'No supported MATLAB C++ compiler is configured. Run mex -setup C++.');
end
if contains(lower(compiler.Manufacturer), 'microsoft')
    compilerFlags = 'CXXFLAGS=$CXXFLAGS /std:c++17 /W4 /EHsc /permissive-';
else
    compilerFlags = 'CXXFLAGS=$CXXFLAGS -std=c++17 -Wall -Wextra -Wpedantic';
end

includeDirectory = fullfile(projectRoot, 'src');
windowsDirectory = fullfile(projectRoot, 'platform', 'windows');
coreSource = fullfile(projectRoot, 'src', 'uartlink.cpp');
serialSource = fullfile(windowsDirectory, 'win32_serial_port.cpp');
targetNames = { ...
    ['uart_link_mex.' mexext], ...
    ['uart_link_read_sfun.' mexext], ...
    ['uart_link_write_sfun.' mexext], ...
    ['uart_link_tests_mex.' mexext]};

% Keep staging under the output directory so final renames stay on-volume.
stagingDirectory = tempname(outputDirectory);
mkdir(stagingDirectory);
try
    commonArguments = { ...
        '-R2018a', ...
        ['-I' includeDirectory], ...
        ['-I' windowsDirectory], ...
        '-outdir', stagingDirectory, ...
        compilerFlags};

    mex(commonArguments{:}, ...
        '-output', 'uart_link_mex', ...
        fullfile(matlabRoot, 'uart_link_mex.cpp'), ...
        coreSource, serialSource);
    mex(commonArguments{:}, ...
        '-output', 'uart_link_read_sfun', ...
        fullfile(matlabRoot, 'uart_link_read_sfun.cpp'));
    mex(commonArguments{:}, ...
        '-output', 'uart_link_write_sfun', ...
        fullfile(matlabRoot, 'uart_link_write_sfun.cpp'));
    mex(commonArguments{:}, ...
        '-output', 'uart_link_tests_mex', ...
        fullfile(projectRoot, 'tests', 'uartlink_tests.cpp'), coreSource);

    if options.RunTests
        runStagedNativeTests(stagingDirectory);
    end

    destinationPaths = cellfun(@(name) fullfile(outputDirectory, name), ...
        targetNames, 'UniformOutput', false);
    publishTargets(stagingDirectory, outputDirectory, destinationPaths, targetNames);
    rehash;
catch exception
    if ~strcmp(exception.identifier, 'uartlink:RollbackFailed') && ...
            isfolder(stagingDirectory)
        rmdir(stagingDirectory, 's');
    end
    rethrow(exception);
end

if isfolder(stagingDirectory)
    rmdir(stagingDirectory, 's');
end
end

function runStagedNativeTests(stagingDirectory)
originalDirectory = pwd;
originalPath = path;
cleanup = onCleanup(@() restoreExecutionContext(originalDirectory, originalPath));
cd(stagingDirectory);
addpath(stagingDirectory, '-begin');
rehash;

% This is the standalone test entry point; no live gateway or S-function is
% cleared. Clearing it selects the staged copy even after an earlier build.
clear uart_link_tests_mex;
if ~uart_link_tests_mex()
    error('uartlink:NativeTestsFailed', ...
        'The staged UARTLink native compatibility tests failed.');
end
clear uart_link_tests_mex;
fprintf('UARTLink native tests passed.\n');
clear cleanup;
end

function restoreExecutionContext(originalDirectory, originalPath)
path(originalPath);
cd(originalDirectory);
rehash;
end

function preflightDestinations(destinationPaths)
for index = 1:numel(destinationPaths)
    destinationPath = destinationPaths{index};
    if ~isfile(destinationPath)
        continue
    end
    try
        probe = System.IO.File.Open(destinationPath, ...
            System.IO.FileMode.Open, System.IO.FileAccess.ReadWrite, ...
            System.IO.FileShare.None);
        probe.Dispose();
    catch exception
        error('uartlink:LockedArtifact', ...
            ['Cannot safely replace existing build artifact %s. It may be ' ...
            'loaded, locked, read-only, or not writable. Close users of this ' ...
            'artifact and check its permissions, then retry. Details: %s'], ...
            destinationPath, exception.message);
    end
end
end

function publishTargets(stagingDirectory, outputDirectory, destinationPaths, targetNames)
try
    publicationLock = System.IO.FileStream( ...
        fullfile(outputDirectory, '.uartlink-build.lock'), ...
        System.IO.FileMode.OpenOrCreate, System.IO.FileAccess.ReadWrite, ...
        System.IO.FileShare.None, int32(4096), System.IO.FileOptions.DeleteOnClose);
catch exception
    error('uartlink:OutputDirectoryLocked', ...
        'Cannot lock %s for UARTLink publication: %s', outputDirectory, exception.message);
end
lockCleanup = onCleanup(@() publicationLock.Dispose());
preflightDestinations(destinationPaths);
backupPaths = cell(size(destinationPaths));
backedUp = false(size(destinationPaths));
published = false(size(destinationPaths));

try
    for index = 1:numel(destinationPaths)
        destinationPath = destinationPaths{index};
        if isfile(destinationPath)
            backupPaths{index} = fullfile(stagingDirectory, ...
                ['backup_' targetNames{index}]);
            try
                System.IO.File.Move(destinationPath, backupPaths{index});
            catch exception
                error('uartlink:LockedArtifact', ...
                    'Could not stage existing artifact %s: %s', ...
                    destinationPath, exception.message);
            end
            backedUp(index) = true;
        end
    end

    for index = 1:numel(destinationPaths)
        stagedPath = fullfile(stagingDirectory, targetNames{index});
        try
            System.IO.File.Move(stagedPath, destinationPaths{index});
        catch exception
            error('uartlink:PublishFailed', ...
                'Could not publish build artifact %s: %s', ...
                destinationPaths{index}, exception.message);
        end
        published(index) = true;
    end
catch publishException
    rollbackMessages = strings(0, 1);
    for index = flip(find(published))
        try
            System.IO.File.Delete(destinationPaths{index});
        catch rollbackException
            rollbackMessages(end + 1) = string(rollbackException.message); %#ok<AGROW>
        end
    end
    for index = flip(find(backedUp))
        try
            System.IO.File.Move(backupPaths{index}, destinationPaths{index});
        catch exception
            rollbackMessages(end + 1) = string(sprintf( ...
                'Could not restore %s from %s: %s', destinationPaths{index}, ...
                backupPaths{index}, exception.message)); %#ok<AGROW>
        end
    end
    if ~isempty(rollbackMessages)
        error('uartlink:RollbackFailed', ...
            ['Publication failed and rollback was incomplete. Original ' ...
            'backups are preserved in %s. Details: %s'], ...
            stagingDirectory, strjoin(rollbackMessages, ' | '));
    end
    rethrow(publishException);
end
clear lockCleanup;
end
