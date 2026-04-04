#!/usr/bin/env python3
import os
import sys

# Standard CGI Header
print("Content-type: text/plain\r\n\r\n")

content_length = os.environ.get("CONTENT_LENGTH", "0")
if content_length and int(content_length) > 0:
    body = sys.stdin.read(int(content_length))
    print(f"ECHO:{body}")
else:
    print("ECHO:NO_BODY")
