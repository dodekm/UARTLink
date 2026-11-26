function tests = test_uart_link_gateway()
%TEST_UART_LINK_GATEWAY Exercise the native gateway without opening a port.

tests = functiontests(localfunctions);
end

function setupOnce(testCase)
testCase.assertEqual(exist('uart_link_mex', 'file'), 3, ...
    'Add the UARTLink MATLAB directory to the path and build the gateway.');
token = intmax('uint64');
testCase.assertFalse(uart_link_mex('isvalid', token));
testCase.TestData.unregisteredToken = token;
end

function testSessionValidation(testCase)
token = testCase.TestData.unregisteredToken;
testCase.verifyFalse(uart_link_mex('isvalid', token));
testCase.verifyFalse(uart_link_mex('isvalid', uint64(0)));
testCase.verifyFalse(uart_link_mex('isvalid', double(1)));
testCase.verifyFalse(uart_link_mex('isvalid', uint64([1, 2])));
testCase.verifyError(@() readOutput(token, 1, 1), 'uartlink:InvalidSession');
testCase.verifyError(@() uart_link_mex('close', token), 'uartlink:InvalidSession');
end

function testReadArguments(testCase)
token = testCase.TestData.unregisteredToken;
testCase.verifyError(@() readOutput(token, 16, 1), 'uartlink:InvalidArgument');
testCase.verifyError(@() readOutput(token, 1, 64), 'uartlink:InvalidArgument');
testCase.verifyError(@() readOutput(token, 1, 1.5), 'uartlink:InvalidArgument');
testCase.verifyError(@() readOutput(token, 1, NaN), 'uartlink:InvalidArgument');
testCase.verifyError(@() readOutput(token, 15, 63), 'uartlink:InvalidSession');
testCase.verifyError(@() readOutput(token, 0, 0), 'uartlink:InvalidSession');
end

function testWriteArguments(testCase)
token = testCase.TestData.unregisteredToken;
testCase.verifyError(@() uart_link_mex('write', token, 1, 1), ...
    'uartlink:InvalidPayload');
testCase.verifyError(@() uart_link_mex('write', token, 1, complex(single(1), single(1))), ...
    'uartlink:InvalidPayload');
testCase.verifyError(@() uart_link_mex('write', token, 1, zeros(64, 1, 'single')), ...
    'uartlink:PayloadTooLarge');
testCase.verifyError(@() uart_link_mex('write', token, 0, zeros(0, 1, 'single')), ...
    'uartlink:InvalidSession');
testCase.verifyError(@() uart_link_mex('write', token, 15, zeros(63, 1, 'single')), ...
    'uartlink:InvalidSession');
end

function testCommandValidation(testCase)
testCase.verifyError(@() uart_link_mex(), 'uartlink:Arity');
testCase.verifyError(@() uart_link_mex('unsupported'), 'uartlink:InvalidCommand');
end

function values = readOutput(token, streamId, elementCount)
values = uart_link_mex('read', token, streamId, elementCount);
end
