#!/usr/bin/env bash

mkdir -p assets/fonts
curl -L -o assets/fonts/DejaVuSans.ttf \
  "https://huggingface.co/Alpha-Romeo/controlnet_inpainting/resolve/main/ControlNet/font/DejaVuSans.ttf"
