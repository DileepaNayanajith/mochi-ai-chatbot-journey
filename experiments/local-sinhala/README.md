# Local Sinhala text experiments

These interactive scripts test translation between Sinhala and English and use
a local Ollama model to answer in English before translating back to Sinhala.
The translation checkpoint is downloaded by Transformers on first use.

## Run the scripts

From this directory, in a Python virtual environment:

```sh
python -m pip install torch transformers sentencepiece requests
python test_translation_cpu.py
```

Use `python test_translation.py` on a Mac with PyTorch MPS available. The CPU
script uses three beams and the MPS script uses one, so their timing difference
does not isolate the effect of the device.

For the optimized JARVIS runs, start Ollama locally and download
`qwen3:1.7b` with `ollama pull qwen3:1.7b`. In a separate terminal with
the virtual environment active, run:

```sh
PYTORCH_ENABLE_MPS_FALLBACK=1 python jarvis_benchmark.py
```

Enter Sinhala text at the prompt. Type `exit` to quit.

| Script | Recorded configuration |
| --- | --- |
| `jarvis_local.py` | Baseline with a float32 translator and Ollama model tag `qwen3:4b-instruct`. This baseline requires that exact tag to be available in Ollama. |
| `jarvis_fast.py` | FP16 translator on MPS, float32 on CPU, smaller `qwen3:1.7b` model, and shorter generation limits. |
| `jarvis_benchmark.py` | Same settings as the fast run, with timings for each stage. |

## Observed results

The project chat recorded these text-pipeline timings in seconds. This table
preserves the reported runs. It does not include audio capture or playback.

| Prompt | To English | Ollama | To Sinhala | Total |
| --- | ---: | ---: | ---: | ---: |
| ඔයා කවුද | 1.24 | 0.49 | 0.47 | 2.20 |
| ESP32 කියන්නේ මොකක්ද? | 1.36 | 0.72 | 0.89 | 2.97 |
| ඔයාට මට උදව් කරන්න පුළුවන්ද? | 0.98 | 0.67 | 0.74 | 2.39 |

Mean total latency was 2.52 seconds. Translation accounted for about 75% of
the measured time. Several settings changed between variants, so these
observations do not measure the speedup attributable to FP16 alone.

The translator repeated the first question and added an unsolicited statement
about being nervous to the third question. The added text changed Ollama's
answer. The ESP32 reply also had awkward word breaks in Sinhala. The earlier
chat proposed a separate beam-search quality variant. There is no corresponding
local script or measured result in this experiment.
