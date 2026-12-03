# Recorded drive

`model3-drive.log` is one minute of a Tesla Model 3's "party" CAN bus,
from comma.ai's [commaCarSegments](https://huggingface.co/datasets/commaai/commaCarSegments)
(segment `3b747326f67476fc/00000003--be5f7dfd59/10`, bus 0), as candump
lines. Only the frames of the six messages `profiles/model3.ini` reads
are kept (DI_speed, DI_systemStatus, DI_state, ESP_B, UI_warning,
EPAS3S_sysStatus): 19205 frames.

commaCarSegments is published under the MIT licence, as its dataset card
states:

> Permission is hereby granted, free of charge, to any person obtaining a
> copy of this software and associated documentation files (the
> "Software"), to deal in the Software without restriction, including
> without limitation the rights to use, copy, modify, merge, publish,
> distribute, sublicense, and/or sell copies of the Software, and to
> permit persons to whom the Software is furnished to do so, subject to
> the following conditions:
>
> The above copyright notice and this permission notice shall be included
> in all copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
> OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
> MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
> NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
> DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
> OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR
> THE USE OR OTHER DEALINGS IN THE SOFTWARE.

The rest of the car (locks, windows, battery, climate, tyres, odometer)
is carside's body model, `src/carsim.c`; nothing of it was recorded.
