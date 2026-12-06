#!/usr/bin/env bash
set -euo pipefail

fail() { printf 'tela-h3: %s\n' "$*" >&2; exit 1; }

[[ $(uname -s) == Linux && $(uname -m) == x86_64 ]] || fail 'Requires Linux x86_64.'
mode=${1:-serve}
case "$mode" in serve|prepare) ;; *) fail 'Usage: tela-h3-vast.sh [serve|prepare]' ;; esac
[[ $# -le 1 ]] || fail 'Usage: tela-h3-vast.sh [serve|prepare]'

export TELA_MODELS="${TELA_MODELS:-$HOME/.tela/models}"
tela_dir=${TELA_INSTALL_DIR:-$HOME/.tela/releases}
listen=${TELA_LISTEN:-127.0.0.1:8765}
version=v0.4.34

if command -v nvidia-smi >/dev/null; then
  capabilities=$(nvidia-smi --query-gpu=compute_cap --format=csv,noheader,nounits)
  [[ $capabilities == *12.0* ]] || fail 'The pinned Linux release and NVFP4 encoder require an sm_120 GPU.'
fi

packages=()
command -v curl >/dev/null || packages+=(curl ca-certificates)
if ! command -v ffmpeg >/dev/null || ! command -v ffprobe >/dev/null; then
  packages+=(ffmpeg)
fi
command -v flock >/dev/null || packages+=(util-linux)
if ((${#packages[@]})); then
  [[ $EUID == 0 ]] && command -v apt-get >/dev/null || fail "Install these packages first: ${packages[*]}"
  apt-get -o Acquire::Retries=3 update
  DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 install -y --no-install-recommends "${packages[@]}"
fi

mkdir -p "$tela_dir" "$TELA_MODELS"
exec 9>"$tela_dir/.bootstrap.lock"
flock -n 9 || fail 'Another Tela H3 startup is using this install directory.'

file_size() {
  if [[ -f $1 ]]; then stat -c %s -- "$1"; else printf '0\n'; fi
}

download() {
  local url=$1 dest=$2 size=$3 sha=$4
  local partial="$dest.part"
  if [[ $(file_size "$dest") == "$size" ]]; then return; fi
  mkdir -p "$(dirname "$dest")"
  if (( $(file_size "$partial") > size )); then rm -f -- "$partial"; fi
  if [[ $(file_size "$partial") != "$size" ]]; then
    printf 'tela-h3: downloading %s\n' "${dest##*/}" >&2
    curl --fail --silent --show-error --location --proto '=https' --proto-redir '=https' \
      --connect-timeout 20 --speed-time 120 --speed-limit 1024 --retry 4 \
      --continue-at - --output "$partial" "$url"
  fi
  if [[ $(file_size "$partial") != "$size" ]] ||
     [[ $(sha256sum < "$partial") != "$sha  -" ]]; then
    rm -f -- "$partial"
    fail "Download verification failed for ${dest##*/}."
  fi
  mv -f -- "$partial" "$dest"
}

tela="$tela_dir/$version/bin/tela"
if [[ ! -x $tela ]]; then
  archive=tela-linux-x86_64.tar.gz
  download "https://github.com/sfumato-ai/tela/releases/download/$version/$archive" \
    "$tela_dir/$archive" 612733655 38028859db66a76a1d214b6083d813f67caf311017f36d68911bb9494a58a1ef
  staging=$(mktemp -d "$tela_dir/.extract.XXXXXXXX")
  trap 'rm -rf -- "$staging"' EXIT
  tar -xzf "$tela_dir/$archive" -C "$staging"
  "$staging/bin/tela" --version
  mv -T -- "$staging" "$tela_dir/$version"
  trap - EXIT
  rm -f -- "$tela_dir/$archive"
fi

comfy=https://huggingface.co/Comfy-Org/MiniMax-H3/resolve/4b53a35191437de05370da548e59aeabe2a5a09a
pih3=https://huggingface.co/Lakonik/pi-H3/resolve/dc5e89e06d898f014f705e6b1108fa5b25f3b396
olivia=https://huggingface.co/OliviaRossi/Minimax-H3-Sulphur3-10Erosmax-SingularityV2-TriPrism-TurboFusion/resolve/777511961b98ff813f34c64f16ce2c4d9c2e6aa7
checkpoint=Sulphur3_10ErosMax_SingularityV2_TriPRISM_TurboFusion_realism_int8_convrot.safetensors

while read -r source path size sha; do
  download "$source" "$TELA_MODELS/$path" "$size" "$sha"
done <<EOF
$olivia/$checkpoint diffusion_models/$checkpoint 21057666992 75e7dbd540aaac8a14545fc01780da3c9940b89aed2c523f2f7786d36558540f
$comfy/text_encoders/qwen3vl_32b_minimax_h3_nvfp4_awq.safetensors text_encoders/qwen3vl_32b_minimax_h3_nvfp4_awq.safetensors 15687142551 35a88d51044231fe332301d7a62aa81e3f2cba62febeb446e2c1e3e0ef76f2c6
$comfy/vae/minimax_h3_video_vae_int8_convrot.safetensors vae/minimax_h3_video_vae_int8_convrot.safetensors 2811065184 52a2c8c73583c86e4f41cdcce3a6ad0ea562987bc0bf3d60a0cef5f5c8e60c0e
$comfy/vae/minimax_h3_audio_vae_fp32.safetensors vae/minimax_h3_audio_vae_fp32.safetensors 605254808 8e505d95dd1561d47abd43d4238fd40d9bb1ae9e147ed0a4cba778d76ae4db48
$pih3/pi_h3_1_5_2step_dwd_adapter_int8_convrot.safetensors loras/pi_h3_1_5_2step_dwd_adapter_int8_convrot.safetensors 2192176240 486ec7a69badeafadc12876c6a45321f83dcbfb55775dd4f222e04657a3a9a5c
$pih3/pi_h3_1_5_4step_dwd_adapter_int8_convrot.safetensors loras/pi_h3_1_5_4step_dwd_adapter_int8_convrot.safetensors 2192176240 107f17aa1b6e4e228f0fdfd7620090546c6b23fdc6a90d515a33dcfff7b7f3a6
EOF

"$tela" doctor --models "$TELA_MODELS"
if [[ $mode == prepare ]]; then exit 0; fi

exec "$tela" serve --models "$TELA_MODELS" --checkpoint "$TELA_MODELS/diffusion_models/$checkpoint" \
  --quant dit=int8 --quant text=nvfp4a8 --quant vae-video-dec=int8 \
  --lora none --sampler euler --steps 8 --shift 12/3 --listen "$listen"
