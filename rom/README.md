# Put your ROM here

Copy your patched ROM into this folder and name it **`cv.nes`**:

```
rom/
├── README.md   (this file)
└── cv.nes      (your ROM, which you add)
```

- It must be one of the versions listed in the main README under [Getting the ROM](../README.md#-getting-the-rom):
  the English co-op ROM, or the co-op hack over the Portuguese translation. The build checks its SHA-1 and stops if it
  doesn't match. You can swap between them at any time: the next build notices and redoes the translation step.
- Git ignores everything in this folder except this README, so your ROM is never uploaded.
- No ROM is included with Multivania, and none can be provided.
