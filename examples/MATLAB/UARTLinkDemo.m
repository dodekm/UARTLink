%% UARTLink MATLAB demonstration
% This script demonstrates the public MATLAB API against the accompanying
% examples/UARTLinkServer/UARTLinkServer.ino Arduino sketch.
%
% Before running it:
%   1. Upload UARTLinkServer.ino to the Arduino.
%   2. Run matlab/build_uart_link.m once to build the native components.
%   3. Set portNumber below to the Arduino's Windows COM-port number.

%% Configuration

portNumber = 5;              % COM5; change this for your system.
baudRate = 250000;
streamId = 1;                % The Arduino example implements stream 1.
commandValue = single(2.5);  % Scalar sent to the Arduino.
sampleCount = 20;
samplePeriodSeconds = 0.05;
startupDelaySeconds = 2.0;   % Allows boards that reset when the port opens to boot.
readTimeoutMs = 1000;
writeTimeoutMs = 1000;

validateattributes(portNumber, {'numeric'}, ...
    {'scalar', 'integer', '>=', 1, '<=', 65535}, mfilename, 'portNumber');
validateattributes(streamId, {'numeric'}, ...
    {'scalar', 'integer', '>=', 0, '<=', 15}, mfilename, 'streamId');
validateattributes(commandValue, {'single'}, ...
    {'real', 'finite', 'scalar'}, mfilename, 'commandValue');
validateattributes(sampleCount, {'numeric'}, ...
    {'scalar', 'integer', 'positive'}, mfilename, 'sampleCount');

%% Locate the MATLAB package and native gateway

demoDirectory = fileparts(mfilename('fullpath'));
projectRoot = fileparts(fileparts(demoDirectory));
matlabDirectory = fullfile(projectRoot, 'matlab');

if ~any(strcmpi(strsplit(path, pathsep), matlabDirectory))
    addpath(matlabDirectory);
end

if exist('uart_link_mex', 'file') ~= 3
    error('uartlink:DemoNotBuilt', ...
        ['uart_link_mex is not built. Run build_uart_link from the project''s ' ...
         'matlab directory, then execute this script again.']);
end

%% Open one ownership-safe UARTLink session

fprintf('Opening COM%d at %.0f baud...\n', portNumber, baudRate);
link = uartlink.Connection( ...
    portNumber, ...
    baudRate, ...
    ReadTimeoutMs=readTimeoutMs, ...
    WriteTimeoutMs=writeTimeoutMs);

% The token is an opaque registry key for Simulink, never a native pointer.
fprintf('Connection open: %d; opaque token: %s\n', ...
    link.isOpen(), string(link.Token));

% The script uses try/catch so a transfer failure still closes the COM handle.
try
    if startupDelaySeconds > 0
        fprintf('Waiting %.3g seconds for the device to become ready...\n', ...
            startupDelaySeconds);
        pause(startupDelaySeconds);
    end

    %% Write one scalar value

    fprintf('Writing %.7g to stream %d...\n', commandValue, streamId);
    link.write(streamId, commandValue);

    %% Read timestamped scalar values

    sampleNumber = (1:sampleCount).';
    hostElapsedSeconds = zeros(sampleCount, 1);
    deviceTimestamp = zeros(sampleCount, 1);
    receivedValue = zeros(sampleCount, 1, 'single');
    hostTimer = tic;

    for index = 1:sampleCount
        [value, timestamp] = link.read(streamId, 1);

        receivedValue(index) = value(1);
        deviceTimestamp(index) = timestamp;
        hostElapsedSeconds(index) = toc(hostTimer);

        fprintf('Sample %d/%d: value=%.7g, device timestamp=%.7g\n', ...
            index, sampleCount, receivedValue(index), deviceTimestamp(index));

        if index < sampleCount && samplePeriodSeconds > 0
            pause(samplePeriodSeconds);
        end
    end

    %% Collect and visualize the results

    measurements = table( ...
        sampleNumber, ...
        hostElapsedSeconds, ...
        deviceTimestamp, ...
        receivedValue, ...
        VariableNames={ ...
            'Sample', 'HostElapsedSeconds', 'DeviceTimestamp', 'Value'});

    disp(measurements);

    figure(Name='UARTLink MATLAB Demo');
    plot(measurements.HostElapsedSeconds, double(measurements.Value), '-o');
    grid on;
    xlabel('Host elapsed time (s)');
    ylabel('Received value');
    title(sprintf('UARTLink stream %d on COM%d', streamId, portNumber));

    %% Close the session explicitly

    link.close();
    fprintf('Connection closed.\n');
catch exception
    % delete() performs best-effort native cleanup and is safe after close().
    delete(link);
    rethrow(exception);
end
