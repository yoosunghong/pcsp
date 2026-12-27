"""Generate original Canal foley with the ElevenLabs sound-effects skill. Explicit, paid, offline authoring step."""
import json
import os
from pathlib import Path
import urllib.error
import urllib.request

OUT = Path(__file__).resolve().parents[1] / "Saved/Canal/Audio"
CUES = {
    "Rain": (16, "Seamless outdoor ambience. Steady gentle rain in an old cobbled town square, distinct small drops pattering on stone and awnings, soft broad wash behind. No thunder, traffic, voices, or music."),
    "Crowd": (18, "Seamless outdoor ambience in a lively pedestrian market square, natural relaxed overlapping adult voices, low indistinct conversations several metres away, occasional warm soft chuckles, broad perspective. No distinct words, vehicles or music."),
    "WalkL": (.55, "One isolated light step of a hard leather heeled boot on a stone tile, crisp heel click then slight sole contact, immediate attack, studio foley, dry and close."),
    "WalkR": (.55, "One isolated footfall of a woman's leather shoe on cobblestone, clean short clack with a soft sole tap, immediate, close microphone, dry studio foley."),
    "RunL": (.5, "One quick firm running footfall on cobblestones, a leather boot sole hits hard with a satisfying short clop. Immediate attack, isolated close foley."),
    "RunR": (.5, "Single running footstep of a hard soled boot on stone, sharp slap and a bassy knock together. Fast attack, dry isolated foley."),
    "Cloth": (.6, "A single brief soft swish of a cotton cloak as the wearer strides, soft fabric rustle, isolated dry close studio foley, no other sounds."),
    "Jump": (.65, "A single athletic jump takeoff, quick leather sole scrape and airy upward cape flutter whoosh. Dry close foley, immediate, no music or voice."),
    "Land": (.7, "Landing after a jump on stone pavement, leather boots hit in one weighty double thump with brief cloth settling. Immediate, dry close foley."),
}


def generate():
    OUT.mkdir(parents=True, exist_ok=True)
    for name, (seconds, prompt) in CUES.items():
        path = OUT / (name + ".wav")
        if path.exists():
            continue
        data = dict(text=prompt, model_id="eleven_text_to_sound_v3", duration_seconds=seconds,
                    loop=name in ("Rain", "Crowd"), prompt_influence=.48)
        request = urllib.request.Request(
            "https://api.elevenlabs.io/v1/sound-generation?output_format=wav_44100",
            data=json.dumps(data).encode(),
            headers={"xi-api-key": os.environ["ELEVENLABS_API_KEY"], "Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=100) as response:
                audio = response.read()
        except urllib.error.HTTPError as error:
            detail = json.loads(error.read()).get("detail", {})
            raise SystemExit((error.code, str(detail).replace(os.environ["ELEVENLABS_API_KEY"], "***")[:250]))
        if audio[:4] != b"RIFF" or audio[8:12] != b"WAVE":
            raise ValueError(f"Unexpected audio format for {name}")
        path.write_bytes(audio)
        print(name, len(audio), flush=True)


if __name__ == "__main__":
    generate()
