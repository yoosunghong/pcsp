"""Generate original Canal foley with the ElevenLabs sound-effects skill. Explicit, paid, offline authoring step.

    python tools/generate_canal_audio.py HeelL HeelR ...   # name the cues to record, or none for all
"""
import json
import os
import sys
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
    # Citizen A wears heeled ankle boots, Citizen B flat leather work boots.
    "HeelL": (.5, "One single footstep of a woman's block heel ankle boot on a stone pavement, light crisp heel tick then a soft toe tap, dry isolated close foley."),
    "HeelR": (.5, "One isolated light heel click of a lady's ankle boot walking on cobblestone, small and neat, immediate attack, dry studio foley."),
    "BootL": (.55, "One single footstep of a man's heavy flat leather boot on stone pavement, low dull thud with a slight sole scuff, dry isolated close foley."),
    "BootR": (.55, "One isolated relaxed footfall of a man's thick rubber and leather boot sole on cobblestone, soft deep knock, immediate attack, dry studio foley."),
    "SnowL": (.6, "One single footstep pressing into fresh snow, short soft crunch, dry isolated close foley."),
    "SnowR": (.6, "One isolated boot step in packed powder snow, compact squeaky crunch, immediate attack, dry close foley."),
    "Splash": (.5, "One small light splash of a shoe stepping in a thin puddle on stone, a few tiny droplets, isolated dry close foley."),
    "Wind": (16, "Seamless outdoor ambience. Soft cold winter wind drifting through a quiet old town street, gentle slow gusts, airy and muffled. No whistling, voices, traffic or music."),
    "Birds": (18, "Seamless outdoor ambience. A few small songbirds chirping sparsely in leafy city trees on a calm sunny day, distant and gentle. No traffic, voices, water or music."),
    "Canal": (14, "Seamless ambience of calm canal water gently lapping against stone walls, small soft ripples close by. No boats, birds, voices or music."),
    "Click": (.5, "One tiny soft elegant user interface click, a delicate wooden and glass tap, very short, clean, no reverb tail."),
    "Select": (.7, "One short gentle magical selection chime for a game interface, a single soft celesta note with a faint sparkle, warm and quiet."),
    "Page": (.6, "One quick soft paper page turn for a game menu opening, light and smooth, close, clean, no other sounds."),
}
LOOPS = ("Rain", "Crowd", "Wind", "Birds", "Canal")


def generate(names):
    OUT.mkdir(parents=True, exist_ok=True)
    for name in names:
        seconds, prompt = CUES[name]
        path = OUT / (name + ".wav")
        if path.exists():
            continue
        data = dict(text=prompt, model_id="eleven_text_to_sound_v3", duration_seconds=seconds,
                    loop=name in LOOPS, prompt_influence=.48)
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
    generate(sys.argv[1:] or CUES)
