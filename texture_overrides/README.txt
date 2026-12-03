Hand-made replacements for tools/upscale_pack.py. Any PNG here (any
subfolder, any size) whose name ends _<16 hex key>.png is used as it is in
place of that texture's upscale the next time the pack is built.

Start one from the current upscale, with the original beside it:
    tools/.venv/Scripts/python tools/upscale_pack.py --edit "Title/Title/256x256_BF711D75523E2FBF.png"
then paint over texture_overrides/Title/Title/256x256_BF711D75523E2FBF.png and
rebuild the pack. Keep the alpha channel: transparent texels stay transparent.
