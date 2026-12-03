import time
import torch
import requests
from transformers import AutoTokenizer, AutoModelForSeq2SeqLM

MODEL = "kawinduwijewardhane/nllb-sinhala-english"
LLM = "qwen3:1.7b"

device = torch.device(
    "mps" if torch.backends.mps.is_available() else "cpu"
)

print("Loading translation engine...")

tokenizer = AutoTokenizer.from_pretrained(
    MODEL,
    extra_special_tokens={}
)

model = AutoModelForSeq2SeqLM.from_pretrained(MODEL)
model = model.half().to(device) if device.type == "mps" else model.to(device)
model.eval()

def translate(text, source, target):
    tokenizer.src_lang = source

    inputs = tokenizer(
        text,
        return_tensors="pt",
        truncation=True,
        max_length=256
    ).to(device)

    with torch.inference_mode():
        output = model.generate(
            **inputs,
            forced_bos_token_id=tokenizer.convert_tokens_to_ids(target),
            max_new_tokens=80,
            num_beams=1,
            repetition_penalty=1.15
        )

    result = tokenizer.decode(
        output[0],
        skip_special_tokens=True
    )
    del inputs, output
    if device.type == "mps":
        torch.mps.empty_cache()
    return result

def ask_jarvis(question):
    response = requests.post(
        "http://127.0.0.1:11434/api/chat",
        json={
            "model": LLM,
            "messages": [
                {
                    "role": "system",
                    "content": (
                        "You are JARVIS, a helpful personal "
                        "AI assistant. Reply in short, accurate "
                        "English sentences. Use one sentence only, with fewer than 20 words whenever possible."
                    )
                },
                {
                    "role": "user",
                    "content": question
                }
            ],
            "stream": False,
            "think": False,
            "options": {
                "temperature": 0.3,
                "num_predict": 60,
                "num_ctx": 1024
            }
        },
        timeout=120
    )

    response.raise_for_status()
    return response.json()["message"]["content"]

print("\nJARVIS LOCAL AI ONLINE")
print("Device:", device)
print("LLM:", LLM)

while True:
    question = input("\nYou: ").strip()

    if question.lower() == "exit":
        break

    if not question:
        continue

    try:
        start = time.perf_counter()

        english = translate(
            question,
            "sin_Sinh",
            "eng_Latn"
        )

        print("Translated:", english)
        t1 = time.perf_counter()
        print(f"Input translation: {t1-start:.2f}s")

        answer = ask_jarvis(english)
        print("AI English:", answer)
        t2 = time.perf_counter()
        print(f"LLM time: {t2-t1:.2f}s")

        sinhala = translate(
            answer,
            "eng_Latn",
            "sin_Sinh"
        )

        print("JARVIS:", sinhala)
        print(f"Output translation: {time.perf_counter()-t2:.2f}s")
        print(f"Total time: {time.perf_counter()-start:.2f}s")

    except Exception as e:
        print("Error:", e)
