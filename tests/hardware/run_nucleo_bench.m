function run_nucleo_bench(port, mode)
%RUN_NUCLEO_BENCH Verify UARTLink against a flashed NUCLEO-H723ZG.
%   MODE is "demo" for UARTLinkServer or "echo" for UARTLinkBenchEcho.
%   Add the directory with the built UARTLink MATLAB artifacts to the path.

arguments
    port (1, 1) double {mustBeInteger, mustBePositive}
    mode (1, 1) string {mustBeMember(mode, ["demo", "echo"])}
end

link = uartlink.Connection(port, 250000, ReadTimeoutMs=250, WriteTimeoutMs=250);
cleanup = onCleanup(@() delete(link));
assert(link.isOpen());
if mode == "demo"
    verifyDemo(link, port);
    verifySimulink(link);
else
    verifyEcho(link);
end
link.close();
assert(~link.isOpen());
clear cleanup;
end

function verifyDemo(link, port)
expectError(@() uartlink.Connection(port, 250000), 'uartlink:TransferFailed');
initialCount = link.read(4, 1);
elapsed = zeros(1000, 1);
previousTimestamp = -Inf;
for index = 1:numel(elapsed)
    value = single((mod(index * 499, 8001) - 4000) / 4);
    started = tic;
    link.write(1, value);
    [readback, timestamp] = link.read(2, 1);
    elapsed(index) = toc(started);
    assert(readback == value && timestamp >= previousTimestamp, ...
        'Demo setpoint or timestamp mismatch on pair %d.', index);
    previousTimestamp = timestamp;
end
assert(link.read(4, 1) == initialCount + numel(elapsed));
assert(link.read(3, 1) == 0, 'Unexpected default client timestamp.');
measurement = link.read(1, 1);
assert(measurement >= value && measurement <= value + 1);

expectError(@() link.read(15, 1), 'uartlink:TransferFailed');
expectError(@() link.write(1, single([1 2])), 'uartlink:TransferFailed');
expectError(@() link.write(1, single(NaN)), 'uartlink:TransferFailed');
expectError(@() link.write(1, single(1001)), 'uartlink:TransferFailed');
assert(link.read(4, 1) == initialCount + numel(elapsed));
assert(link.read(2, 1) == value, 'A rejected write changed the setpoint.');
reportLatency('MATLAB demo', elapsed);
fprintf('Demo passed exclusive-open, timestamps, rejection, and recovery checks.\n');
end

function verifySimulink(link)
library = 'UARTLinkSimulink';
model = 'uartlink_nucleo_bench_model';
assert(~bdIsLoaded(library) && ~bdIsLoaded(model), ...
    'Use a fresh MATLAB process for the Nucleo bench test.');
load_system(library);
cleanupLibrary = onCleanup(@() close_system(library, 0));
new_system(model);
cleanupModel = onCleanup(@() close_system(model, 0));
set_param(model, 'Solver', 'ode4', 'SolverType', 'Fixed-step', ...
    'FixedStep', '0.025', 'StopTime', '0.2');
add_block([library '/UARTLink Write'], [model '/Write'], ...
    'connection_token', 'benchLinkToken', 'stream_id', '1', ...
    'sample_period', '0.05');
add_block([library '/UARTLink Read'], [model '/Read'], ...
    'connection_token', 'benchLinkToken', 'stream_id', '2', ...
    'sample_period', '0.05');
add_block('simulink/Sources/Constant', [model '/Command'], 'Value', 'single(42.5)');
add_block('simulink/Signal Attributes/Data Type Conversion', [model '/Double'], ...
    'OutDataTypeStr', 'double');
add_block('simulink/Continuous/Integrator', [model '/State']);
addLog(model, 'Readback', 'readback');
addLog(model, 'DeviceTime', 'deviceTime');
addLog(model, 'Trajectory', 'trajectory');
add_line(model, 'Command/1', 'Write/1');
add_line(model, 'Read/1', 'Readback/1');
add_line(model, 'Read/2', 'DeviceTime/1');
add_line(model, 'Read/1', 'Double/1');
add_line(model, 'Double/1', 'State/1');
add_line(model, 'State/1', 'Trajectory/1');

initialCount = link.read(4, 1);
input = Simulink.SimulationInput(model);
input = input.setVariable('benchLinkToken', link.Token);
output = sim(input);
assert(link.read(4, 1) == initialCount + 5, ...
    'The board did not accept exactly five Simulink writes.');
assert(numel(output.readback.Time) == 5 && all(output.readback.Data(2:end) == 42.5));
assert(numel(output.deviceTime.Time) == 5 && all(diff(output.deviceTime.Data) >= 0));
fprintf('Simulink passed with five reads and five writes at 50 ms sample hits.\n');
clear cleanupModel cleanupLibrary;
end

function addLog(model, block, variable)
add_block('simulink/Sinks/To Workspace', [model '/' block], ...
    'VariableName', variable, 'SaveFormat', 'Timeseries');
end

function verifyEcho(link)
link.write(0, zeros(0, 1, 'single'));
[empty, timestamp] = link.read(0, 0);
assert(isempty(empty) && isa(empty, 'single') && timestamp >= 0);

% Generate distinct bit patterns with explicit wrap, in integer range.
bits = [uint32([hex2dec('80000000'), hex2dec('7FC00011'), hex2dec('7F800000')]), ...
    uint32(mod(uint64(1:60) .* uint64(3266489917), uint64(4294967296)))];
payload = typecast(bits, 'single');
for width = 1:63
    link.write(15, payload(1:width));
    actual = link.read(15, width);
    assert(isequal(typecast(actual(:).', 'uint32'), bits(1:width)), ...
        'Echo mismatch at width %d.', width);
end

elapsed = zeros(500, 1);
for index = 1:numel(elapsed)
    payload(end) = single(index);
    started = tic;
    link.write(15, payload);
    actual = link.read(15, 63);
    elapsed(index) = toc(started);
    assert(isequal(typecast(actual(:).', 'uint32'), typecast(payload, 'uint32')), ...
        'Maximum MATLAB payload mismatch on pair %d.', index);
end
reportLatency('MATLAB vector echo', elapsed);
fprintf('Echo passed all MATLAB widths from 0 through 63 and preserved float bits.\n');
end

function expectError(operation, identifier)
try
    operation();
catch exception
    assert(strcmp(exception.identifier, identifier), '%s', exception.message);
    return
end
error('uartlink:BenchExpectedFailure', 'Expected %s.', identifier);
end

function reportLatency(name, elapsed)
values = sort(1000 * elapsed);
fprintf('%s | %d pairs | median %.3f ms | p95 %.3f ms | max %.3f ms\n', ...
    name, numel(values), median(values), values(ceil(0.95 * numel(values))), values(end));
end
