#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
colab=/root/.local/bin/colab
trap '/root/.local/bin/colab stop -s omg-foley || true' EXIT
"$colab" new -s omg-foley --gpu "${1:-L4}"
"$colab" ssh -s omg-foley -- 'cat > /content/generate_weather_foley.py' < tools/generate_weather_foley.py
"$colab" ssh -s omg-foley -- 'bash -seu' <<'REMOTE'
cd /content
nvidia-smi
python -m pip install -q 'diffusers==0.32.2' 'transformers==4.49.0' 'huggingface-hub==0.34.4' 'datasets==3.6.0' 'peft==0.14.0' sentencepiece accelerate scipy
curl -fsSL --retry 3 https://raw.githubusercontent.com/declare-lab/TangoFlux/164420faa2b3f8a28bb013ccde7006422a616fc7/tangoflux/model.py -o model.py
echo 'a8d2a49d16d831e954f8db33cb50807fb1b55eec79793b4799dd7c8498b339e6  model.py' | sha256sum -c -
export HF_HUB_DISABLE_IMPLICIT_TOKEN=1 HF_HUB_DISABLE_XET=1 HF_HUB_DOWNLOAD_TIMEOUT=120 USE_TF=0 USE_FLAX=0
python -u generate_weather_foley.py
cd assets/audio/weather
sha256sum -c SHA256SUMS
REMOTE
mkdir -p assets/audio/weather
"$colab" ssh -s omg-foley -- 'cd /content/assets/audio/weather && tar -cf - *.wav manifest.json SHA256SUMS' | tar -xf - -C assets/audio/weather
(cd assets/audio/weather && sha256sum -c SHA256SUMS)
