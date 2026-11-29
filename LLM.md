# About LLM usage in this repository

The core of Silixel (source files in the folder `src/`) has been carefully hand-written. LLM assistance in this code must remain lightweight, fully reviewed, and curated (code carefully checked and tested, naming and style adjusted, comments reviewed and edited).

The tooling built on top of silixel (1) can make  use of LLM code writing. However, each such code contribution has to be clearly indicated in the source (see below). **All commits and all pull requests have to be made by a human contributor
taking responsibility for it**.

```
// LLM assisted <start>
 ...
// LLM assisted <stop>
```
(comment syntax to be adjusted based on language)

LLMs should not be named by brand or model name,
only referred to as 'the LLM'.

> (1) the Silice wave viewer in `src/silice_viewer`.
