function varargout = mock_uart_link_gateway(varargin)
%MOCK_UART_LINK_GATEWAY Source fixture copied to a temporary uart_link_mex.m.

persistent calls failure;
command = string(varargin{1});
if command == "mock-reset"
    calls = struct('Command', {}, 'Token', {}, 'StreamId', {}, ...
        'PayloadClass', {}, 'PayloadSize', {});
    failure = "";
    if nargin == 2
        failure = string(varargin{2});
    end
    return
end
if command == "mock-calls"
    varargout = {calls};
    return
end

token = varargin{2};
streamId = double(varargin{3});

if command == "read"
    elementCount = double(varargin{4});
    payload = zeros(elementCount, 1, 'single');
    varargout = {payload, 0.0};
else
    payload = varargin{4};
    varargout = cell(1, nargout);
end

calls(end + 1) = struct( ...
    'Command', command, ...
    'Token', token, ...
    'StreamId', streamId, ...
    'PayloadClass', class(payload), ...
    'PayloadSize', size(payload));

if strcmpi(command, failure)
    error('uartlink:MockGatewayFailure', 'Requested mock gateway failure.');
end
end
