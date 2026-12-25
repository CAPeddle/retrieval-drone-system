---
title: "cv::boundingRect on a mask can lose edge pixels (OpenCV 4.6)"
captured: 2026-12-25
applies_to: [tracking-core]
tags: [opencv, boundingrect, mask, roi, silent-failure]
problem_type: pattern
source: internal
---

# cv::boundingRect on a mask can lose edge pixels

## Summary

In OpenCV 4.6 (Ubuntu 24.04, x86) `cv::boundingRect(mask)` returns too narrow a box for
some masks whose width is not a multiple of 4. Do not use it to choose the region that a
detector then searches. Scan the rows instead, as `admitted_bounds()` does in
`tracking-core/src/core/tracking/modulation_detector.cpp`.

## What we observed

A mask 5 pixels wide with only x = 0 and x = 1 set gives a box of width 1. Testing every
pair of set pixels on one row:

| Mask width | Wrong boxes | Largest error |
|---|---|---|
| 4, 7, 8, 640, 643 | 0 | - |
| 5, 641 | 3 | 2 columns |
| 6, 10, 14, 642, 854 | 1 | 1 column |

The reviewer's fuzzing with several rows also found wrong boxes at 643 and 1366, so a
clean row above does not make a width safe. OpenCV 4.10 (the Pi 5) was not tested.

## Why it mattered

The laser detector clusters only inside the box of admitted pixels. A pixel outside the
box is a cluster nobody counts, so two clusters (ambiguous, fail closed) became one
detection. The shipped width of 640 was right, and so was every test: the fault showed
once in 600,000 random windows compared with the old implementation.

## How to apply

- Shrinking a search region is a correctness change, not only a speed-up. Compare with the
  full-frame version on random sizes, not just the shipped size.
- `ModulationEquivalence.BorderPixelsAtOddWidths` fails if the call comes back.
