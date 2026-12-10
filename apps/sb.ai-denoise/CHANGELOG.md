# Changes – Noise Filter

Format: one section `## <version>` per release; the app workflow uses it as the release text.

## 1.1.0

- Add a speech mode that tracks changing broadband noise and avoids allocation on the audio thread.

## 1.0.0

- First version: spectral noise reduction per input channel (512-point STFT, noise floor tracked per frequency). Reduces steady noise; speech and sounds that change pass. Adds about 11 ms of delay while it is on. The neural network (RNNoise) of the original plan is not built.
