#!/usr/bin/env python3

# Standard CGI Header
print("Content-type: text/plain\r\n\r\n")

# Generate large output (~100KB)
for i in range(2000):
    print(f"Line {i}: " + "A" * 50)
