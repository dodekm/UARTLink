function blockStructure = slblocks
%SLBLOCKS Register the UARTLink masked block library with Simulink.

browser.Library = 'UARTLinkSimulink';
browser.Name = 'UARTLink';
browser.IsFlat = 1;

blockStructure.Browser = browser;

end
