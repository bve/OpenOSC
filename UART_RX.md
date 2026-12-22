# Experimental ZT703S UART reception over SCPI

This mode requires the STM32 version of the ZT703S. The GD32H737 capture layout is unsupported.

Use CH1 with DC coupling, interleave off, Edge on CH1, Auto sweep and Roll enabled at
200 ms/div. Set the trigger level between the low and high voltages (for example,
1.65 V for a 3.3 V signal). Start acquisition and let it settle. Keep the scope
settings unchanged during reception. The live waveform stops updating while RX owns
the Roll DMA ring and history memory.

1. Send `UART:RX:START 115200` (8N1, idle high). Check `SYST:ERR?` and confirm
   active status before sending data. A busy Roll snapshot can return -221.
   Only retry a rejected start after checking that RX is inactive.
2. Poll `UART:RX:READ?` for a definite-length binary block of 0–300 bytes.
   Drain it frequently. Each read removes those bytes. `UART:RX:COUNT?` returns
   the queued byte count. Block boundaries have no framing significance.
3. Read `UART:RX:STAT?` before stopping. The eight comma-separated fields are
   active, queued bytes, valid frames including FIFO drops, framing errors, FIFO
   drops in bytes, skipped DMA samples, peak sample backlog and fault flag.
4. Drain the last bytes and send `UART:RX:STOP` to discard the queue and release
   Roll memory. Verify inactive status. After a disconnect, check status and stop
   any outstanding session before changing the acquisition settings.

The 65,536-sample ring at 1 MS/s covers about 65 ms of foreground latency.
The 65,536-byte FIFO can hold about 5.69 seconds at full wire rate. Check the
error counters and verify the payload independently when integrity matters.
