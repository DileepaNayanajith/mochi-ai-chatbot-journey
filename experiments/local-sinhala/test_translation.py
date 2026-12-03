import time
import torch
from transformers import AutoTokenizer, AutoModelForSeq2SeqLM

MODEL = "kawinduwijewardhane/nllb-sinhala-english"

print("Loading Sinhala translation model...")

tokenizer = AutoTokenizer.from_pretrained(
    MODEL,
    src_lang="eng_Latn",
    extra_special_tokens={}
)

model = AutoModelForSeq2SeqLM.from_pretrained(MODEL)
device = torch.device("mps")
model = model.to(device)
model.eval()
print("Running on:", device)

print("Model ready!")

while True:
    text = input("\nEnglish: ").strip()

    if text.lower() == "exit":
        break

    if not text:
        continue

    start = time.perf_counter()

    inputs = tokenizer(
        text,
        return_tensors="pt",
        truncation=True,
        max_length=256
    ).to(device)

    with torch.inference_mode():
        output = model.generate(
            **inputs,
            forced_bos_token_id=tokenizer.convert_tokens_to_ids(
                "sin_Sinh"
            ),
            max_new_tokens=128,
            num_beams=1,
            repetition_penalty=1.15
        )

    result = tokenizer.decode(
        output[0],
        skip_special_tokens=True
    )

    print("Sinhala:", result)
    print(f"Time: {time.perf_counter()-start:.2f}s")
