#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

import os
import sys

if __name__ == '__main__':
    os.execv(sys.executable, [sys.executable, 'extract-files.py', '--regenerate_makefiles', *sys.argv[1:]])
