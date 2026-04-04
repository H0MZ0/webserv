#!/usr/bin/env python3
import time

# Standard CGI Header
print("Content-type: text/plain\r\n\r\n")

# Infinite loop to test if server can timeout properly
while True:
    time.sleep(1)
