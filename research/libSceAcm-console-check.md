# libSceAcm: what to measure on a PS5

For a collaborator who can run homebrew on a PS5. Ariel's panner (`system/libs/acm.c`) follows a
game's own CPU version of the same mix (`research/libSceAcm-spec.md`, "What the panner computes").
No console was measured. These runs confirm it or say what to change. Status: **not run**.

## Set-up

Calls, argument order, job words and error codes: `research/libSceAcm-spec.md`. For each case:

- `sceAcmContextCreate(&ctx)`; a batch info `{ buffer, 0, 0x400 }`, the buffer on 128 bytes.
  Every batch starts from a fresh info: the builder moves its offset and size, so a reused one
  would run the earlier jobs again.
- One `sceAcm_Panner` call per block of 256 float32 samples, then
  `sceAcmBatchStartBuffers(ctx, 0, &p, NULL, &batch)` with `p` pointing at the info, then
  `sceAcmBatchWait(ctx, batch, 0xffffffff)`.
- Each job has its own 256-sample output block per channel, and its own source block and parameter
  record; each source has one matrix row, the same for every job of a case.
- Load system module `0x10b` first (`sceSysmoduleLoadModule`): the two games seen using the library
  both do so before they create their context. That it is required is not confirmed.
- Every list, sample block, parameter record and matrix row on 128 bytes. A parameter record is a
  u32 selector, then one float gain per channel. A matrix row is one float gain per channel.
- Which memory type the audio processor can read is not known here. If every output stays
  untouched, try another memory type before recording a result.
- Record every return value, and dump as raw bytes, before and after: outputs, matrix rows,
  parameter records, and 128 guard bytes after each.

Unless a case says otherwise: 1 source, 1 channel, modes 0, no inputs, selector 0, every sample
1.0, output filled with 0.0, matrix gain 0.0, target 1.0. With samples of 1.0 the output is the
gain curve itself.

## Cases

| # | Change | Question | Ariel's answer today |
|---|---|---|---|
| 1 | none | The ramp's shape and ends | `output[n] = (n + 1) / 256`; the last sample is 1.0 |
| 2 | output filled with 8.0 | Added or replaced | added: `8 + (n + 1) / 256` |
| 3 | look at the matrix row after case 1 | Is the target written back | yes: the row holds 1.0 |
| 4 | two jobs in one batch, the same matrix, targets 0.5 then 1.0 | Does the gain carry on between jobs | yes: the first block runs from 1/512 to 0.5, the second goes on to 1.0 |
| 5 | case 4 as two batches (still two output blocks), the second started after the wait | Does it carry between batches | yes, through the matrix row: the same two blocks as case 4 |
| 6 | 3 sources (samples 1, 2, 4), 2 channels, different gains, rows padded with a marker value | The sum, the row layout, the padding | the sum per channel; padding neither read nor written |
| 7 | 300 sources | More sources than word 0 can hold (255) | all 300 are summed |
| 8 | samples and gains that are not exact in binary (0.1, 0.3) | Rounding | not claimed: float32 on the CPU |
| 9 | an inputs list with one block of 16.0, output filled with 8.0 | What `inputs` does | the run stops by name |
| 10 | selector 1 | What the parameter word selects | the run stops by name |
| 11 | source mode 1, then 2; output mode 1 | The modes | the run stops by name |
| 12 | `sceAcmBatchWait` with timeout 0, 1 and 1000, each right after a new large batch (six jobs, the most 0x400 bytes hold, of thousands of sources) | The timeout's unit and answer: also record how long each wait took and whether the outputs were complete when it returned | waits to the end, answers 0 |
| 13 | `sceAcmContextDestroy` with a batch running | Its answer | waits for the batch, answers 0 |

Cases 1 to 5 decide whether the present code is right; do these first. Cases 9 to 11 need the
records to have room for a larger layout than the one above, in case a mode reads more.

## To report

Firmware version, the source of the test program, and per case the return values and the raw dumps.
Results only: no Sony library, header or firmware file.
