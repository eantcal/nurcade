# Third-party notices

nuRCADE itself is released under the [MIT License](COPYING). Its packages also contain the software and
data below. The full texts of the longer licences are in the `licenses` folder of the packages
(`packaging/licenses` in the repository).

## Software

| Component | Used for | Licence |
|---|---|---|
| [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) 1.13.3 | Spoken messages | Apache License 2.0 |
| [espeak-ng](https://github.com/espeak-ng/espeak-ng), inside the sherpa-onnx library, and its `espeak-ng-data` | Pronunciation | GNU GPL version 3 or later |
| [piper-phonemize](https://github.com/csukuangfj/piper-phonemize), inside the sherpa-onnx library | Pronunciation | GNU GPL version 3 or later |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) 1.17.1 | Runs the voice model | MIT License, Copyright (c) Microsoft Corporation |
| [JSON for Modern C++](https://github.com/nlohmann/json) 3.11.3 | World files | MIT License, Copyright (c) 2013-2022 Niels Lohmann |
| [stb](https://github.com/nothings/stb) | Images and Ogg Vorbis sound | Public domain or MIT License, Copyright (c) 2017 Sean Barrett |
| [.NET 8 and WPF](https://github.com/dotnet) | nuRCADE Editor | MIT License, Copyright (c) .NET Foundation and Contributors |
| [Scintilla.NET](https://github.com/VPKSoft/ScintillaNET) 5.3.2.9 | Text editor of nuRCADE Editor | MIT License, Copyright (c) 2018 Jacob Slusser, VPKSoft, cyber960 |
| [Scintilla and Lexilla](https://www.scintilla.org) | Text editor of nuRCADE Editor | Copyright 1998-2021 Neil Hodgson, permissive licence |
| Microsoft Visual C++ runtime | nuRCADE Player | Microsoft Visual Studio redistributable files |

The spoken messages use the unmodified sherpa-onnx library from its
[1.13.3 release](https://github.com/k2-fsa/sherpa-onnx/releases/tag/v1.13.3). Its source, with the exact
versions of espeak-ng and piper-phonemize in its `cmake` folder, is on the same page. nuRCADE also builds
without them: configure with `-DNURCADE_ENABLE_NEURAL_TTS=OFF`.

## MIT License

The components marked MIT are covered by this text, each with its own copyright line above.

> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
> associated documentation files (the "Software"), to deal in the Software without restriction, including
> without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
> following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial
> portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT
> LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO
> EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
> AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE
> OR OTHER DEALINGS IN THE SOFTWARE.

## Voice

`tts-model` holds the voice `en_GB-alan-medium` of [Piper](https://huggingface.co/rhasspy/piper-voices). Its
model card refers to the recordings of Alan Pope published by
[Mycroft AI](https://github.com/MycroftAI/mimic3-voices/tree/master/voices/en_UK/apope_low).

`tts-model/it_IT-paola-medium` holds the Italian voice of the guide and of Elena, also from Piper. Its model card refers
to the [voice datasets of the Open Home Foundation](https://github.com/OHF-Voice/voice-datasets), in the public domain (CC0).

`tts-model/it_IT-riccardo-x_low` holds the Italian voice of the other characters, also from Piper. It was trained on
[The M-AILABS Speech Dataset](https://github.com/imdatceleste/m-ailabs-dataset), under this licence:

> Copyright (c) 2017-2019 by the original creators @ M-AILABS
>
> Copyright (c) 2020 I. Celeste Aurora Solak (github.com/i-celeste-aurora)
>
> Redistribution and use in any form, including any commercial use, with or without modification are permitted
> provided that the following conditions are met:
>
> - Redistributions of source data must retain the above copyright notice, this list of conditions and the
>   following disclaimer.
> - Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
>   products derived from this downloaded data, source-code or binary-code without specific prior written permission.
>
> The data is provided "as is", without warranty of any kind. The full disclaimer is on the page above.

## Pictures, models and sounds

- [Sounds and sprites of the demo](res/worlds/demo_embedded/ASSET_ATTRIBUTIONS.md)
- [Models and surfaces of the demo](https://github.com/eantcal/nurcade/blob/main/tests/fixtures/environment-props/README.md)
