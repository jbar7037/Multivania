#!/bin/bash
# Multivania. Copyright (C) 2026 the Multivania contributors.
# SPDX-License-Identifier: GPL-3.0-or-later (see LICENSE). This program comes with ABSOLUTELY NO WARRANTY.
# Double-click in Finder to build Multivania.app from rom/cv.nes and open it.
cd "$(dirname "$0")"
./build.sh 2>&1 | tee build.log
if [ -d Multivania.app ]; then open Multivania.app; fi
