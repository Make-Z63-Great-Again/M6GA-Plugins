# Known issues of this branch (2026-12-24)

Test branch, not a release. Camera: Nikon Z6III, firmware C2.01.

- `gyro_sidecar`: the camera writes complete `.gcsv` files, but the scale in the
  header is wrong: the values are the angle turned per frame, so the right scale
  depends on the frame rate. Do not use the files for stabilisation yet.
- `photolut`, N-Log shooting: failed on the camera. Photos are still developed
  with the normal look, so an N-Log LUT gives too much contrast. The LUT itself
  is applied correctly.
- `photo_tools`, HEIF: failed on the camera. The photos stay JPEG; cause unknown.
- `safe_format` is on by default, but no card has been formatted with it on a
  camera yet. Back up the card before formatting.
