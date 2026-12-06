# Tela H3 on Vast.ai

Use a Linux x86‑64 CUDA image. The default NVFP4‑AWQ text encoder requires an NVIDIA `sm_120` GPU, such as an RTX 5060 or RTX 5090. On an RTX 3090 (`sm_86`), set `TELA_TEXT_QUANT=w4a8` in the Vast environment or export it before executing the script. The pinned Tela v0.4.35 release includes its CUDA 12.8 runtime libraries. The CUDA 13 image supplies the container environment, and the Vast host supplies the NVIDIA driver.

Set **Disk Space** to **70 GB** in the Vast instance search. Downloads total 45.59 GB with NVFP4‑AWQ or 44.62 GB with W4A8, including a 613 MB Tela archive. The remaining space covers the container image, release extraction, cache, and initial video outputs.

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

The script installs six weight files totaling 44.97 GB with NVFP4‑AWQ or 44.01 GB with W4A8.

| Component | Weights |
| --- | --- |
| DiT | OliviaRossi Sulphur3 / 10ErosMax / SingularityV2 TriPRISM TurboFusion, INT8 ConvRot |
| Text encoder | Qwen3‑VL 32B NVFP4‑AWQ (`text=nvfp4a8`) or Qwen3‑VL 32B INT4 (`text=w4a8`) |
| VAEs | MiniMax H3 Video INT8 ConvRot and Audio FP32 |
| Adapter | Lakonik Pi‑H3 1.5 DWD INT8 ConvRot, 4‑step |
| Reference LoRA | HikariDawn CodecOPSD-H3-Ref2VA, reference-only at strength `1.0` |

The server starts with the OliviaRossi checkpoint and Pi‑H3 1.5 4‑step DWD adapter, using `piflow`, CFG `1.0`, and video/audio shift `12/3`. A default `/v1/videos` request inherits these settings, CodecOPSD reference-token pruning, and a 0.4 MP guide-video size. A path suffix such as `/path/guide.mp4:0.28mp` overrides the guide size. Output resolution uses the request's `width` and `height`. The DWD adapter decodes video directly, the Video VAE encodes image conditioning, and the Audio VAE decodes generated audio.

## Completion webhook

Tela returns `202` and a job ID from `POST /v1/videos`. It exposes terminal status at `GET /v1/videos/{id}` and serves the MP4 at `GET /v1/videos/{id}/content` after completion. An authenticated wrapper on the same Vast instance can accept job submissions, save the application job ID and Tela job ID, and check Tela's status over loopback. Lets Gen can receive completion through the webhook.

On success, the wrapper should copy the MP4 to durable storage before posting a signed callback with the job ID, status, and result URL. On failure it should send the job ID and error. Use a configured callback destination, retry delivery with a stable event ID, and have the receiver deduplicate it. Retain the pending delivery across wrapper restarts. A lost Tela job after a process restart needs explicit reconciliation because Tela holds the job queue in that process.
