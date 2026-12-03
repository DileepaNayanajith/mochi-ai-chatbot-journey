import time
import torch
import requests
from transformers import AutoTokenizer, AutoModelForSeq2SeqLM

MODEL = "kawinduwijewardhane/nllb-sinhala-english"
LLM = "qwen3:4b-instruct"

device = torch.device(
    "mps" if torch.backends.mps.is_available() else "cpu"
)

print("Loading translation engine...")

tokenizer = AutoTokenizer.from_pretrained(
    MODEL,
    extra_special_tokens={}
)

model = AutoModelForSeq2SeqLM.from_pretrained(MODEL)
model = model.to(device)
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
            max_new_tokens=128,
            num_beams=1,
            repetition_penalty=1.15
        )

    return tokenizer.decode(
        output[0],
        skip_special_tokens=True
    )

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
                        "English sentences."
                    )
                },
                {
                    "role": "user",
                    "content": question
                }
            ],
            "stream": False,
            "options": {
                "temperature": 0.3,
                "num_predict": 100,
                "num_ctx": 2048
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

        answer = ask_jarvis(english)
        print("AI English:", answer)

        sinhala = translate(
            answer,
            "eng_Latn",
            "sin_Sinh"
        )

        print("JARVIS:", sinhala)
        print(f"Total time: {time.perf_counter()-start:.2f}s")

    except Exception as e:
        print("Error:", e)
