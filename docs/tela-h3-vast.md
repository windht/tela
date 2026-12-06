# Tela H3 on Vast.ai

Use a Linux x86‑64 CUDA image with an NVIDIA `sm_120` GPU, such as an RTX 5060 or RTX 5090. The pinned Tela v0.4.34 release includes its CUDA 12.8 runtime libraries. The CUDA 13 image supplies the container environment, and the Vast host supplies the NVIDIA driver. Allow about 45.16 GB for downloads plus space for the image, cache, extracted release, and generated videos.

Paste this into the Vast **On-start Script** field. The script installs Tela and downloads the weights inside the instance. It runs `tela doctor` before launching the server in the foreground.

```bash
#!/usr/bin/env bash
set -euo pipefail
script=$(mktemp /tmp/tela-h3-vast.XXXXXXXX)
curl -fsSL https://raw.githubusercontent.com/windht/tela/codex/tela-h3-vast/scripts/tela-h3-vast.sh -o "$script"
exec bash "$script"
```

`TELA_MODELS` and `TELA_INSTALL_DIR` default to `~/.tela/models` and `~/.tela/releases`. Set them to paths on your mounted volume to reuse the weights and binary on a replacement instance. Interrupted downloads resume from `.part` files. New downloads are checked against pinned SHA‑256 digests. Startup reuses finished files of the expected size. Run the script with `prepare` to download and run diagnostics without starting the server.

Tela listens on `127.0.0.1:8765` by default. Set `TELA_LISTEN` for a different private bind address. Check readiness inside the instance with `curl -fsS http://127.0.0.1:8765/health`.

## Weights and sampling

The script installs six files totaling 44.55 GB.

| Component | Weights |
| --- | --- |
| DiT | OliviaRossi Sulphur3 / 10ErosMax / SingularityV2 TriPRISM TurboFusion, INT8 ConvRot |
| Text encoder | Qwen3‑VL 32B NVFP4‑AWQ, `text=nvfp4a8` |
| VAEs | MiniMax H3 Video INT8 ConvRot and Audio FP32 |
| Adapters | Lakonik Pi‑H3 1.5 DWD INT8 ConvRot, 2‑step and 4‑step |

The merge's model card recommends Euler at 8 steps with 12/3 video/audio shift. The script uses those settings by default. Tela's documented Pi‑H3 recipes use the official `minimax_h3_fl2va_pruned_int8_convrot.safetensors` base. Validate the OliviaRossi merge with each adapter before relying on either Pi‑H3 preset. For that test, send `sampler: "piflow"`, `cfg: 1.0`, `steps: 2` or `4`, and the matching `dwd_adapter` filename to `/v1/videos`. The DWD adapter decodes video directly, the Video VAE encodes image conditioning, and the Audio VAE decodes generated audio.

## Completion webhook

Tela v0.4.34 returns `202` and a job ID from `POST /v1/videos`. It exposes terminal status at `GET /v1/videos/{id}` and serves the MP4 at `GET /v1/videos/{id}/content` after completion. An authenticated wrapper on the same Vast instance can accept job submissions, save the application job ID and Tela job ID, and check Tela's status over loopback. Lets Gen can receive completion through the webhook.

On success, the wrapper should copy the MP4 to durable storage before posting a signed callback with the job ID, status, and result URL. On failure it should send the job ID and error. Use a configured callback destination, retry delivery with a stable event ID, and have the receiver deduplicate it. Retain the pending delivery across wrapper restarts. A lost Tela job after a process restart needs explicit reconciliation because Tela holds the job queue in that process.
