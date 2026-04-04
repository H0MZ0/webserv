#!/usr/bin/env python3
import os

# Standard CGI Header
print("Content-type: text/plain\r\n\r\n")

# Print all environment variables for verification
for key, value in sorted(os.environ.items()):
    print(f"{key}={value}")
