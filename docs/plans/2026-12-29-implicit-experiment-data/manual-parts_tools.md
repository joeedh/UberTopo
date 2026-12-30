
## Requirements

A line `require MEASUREMENT >= VALUE` (or `<=`, `=`) is checked in every build:
`pieces`, `holes` (through-holes of the whole model), `volume`, `clearance(A, B)`, `thickness(A)`, `size_x`, `size_y`, `size_z`, `top`, `bottom`. The last five
can have a part, as in `top(limb)`. Example: `require clearance(limb, post) >= 2 cm`.
