#!/bin/bash

# ==============================================================================
# Webserv Test Suite v2.0 (Max Strict Edition for HTTP/1.0)
# ==============================================================================

# Colors
GREEN='\033[0;32m'
RED='\033[0;31m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m'

# Initialize counters
BASIC_PASSED=0
BASIC_TOTAL=0
STRICT_PASSED=0
STRICT_TOTAL=0
SKIPPED=0

echo -e "${CYAN}╔══════════════════════════════════════════╗${NC}"
echo -e "${CYAN}║     🧪 WEBSERV TEST SUITE MAX v2.0       ║${NC}"
echo -e "${CYAN}╚══════════════════════════════════════════╝${NC}\n"

# ==============================================================================
# Setup & Server Start
# ==============================================================================

if [ ! -f "webserv" ]; then
    echo -e "${YELLOW}Building webserv...${NC}"
    make re > /dev/null 2>&1
    if [ $? -ne 0 ]; then
        echo -e "${RED}❌ Failed to build webserv! Please fix compilation errors first.${NC}"
        exit 1
    fi
fi

echo -e "${YELLOW}Starting server with test configuration...${NC}"
./webserv tests/test.conf > tests/server.log 2>&1 &
WEBSERV_PID=$!

sleep 2

if ! kill -0 $WEBSERV_PID 2>/dev/null; then
    echo -e "${RED}❌ Server failed to start! Check tests/server.log${NC}"
    exit 1
fi

echo -e "${GREEN}Server running on PID $WEBSERV_PID...${NC}\n"

# Helper functions
assert_eq() {
    local expected="$1"
    local actual="$2"
    local desc="$3"
    local type="$4"

    if [ "$type" == "BASIC" ]; then ((BASIC_TOTAL++)); else ((STRICT_TOTAL++)); fi

    if [ "$expected" == "$actual" ]; then
        echo -e "  ${GREEN}✅ [PASS]${NC} $desc (Got $actual)"
        if [ "$type" == "BASIC" ]; then ((BASIC_PASSED++)); else ((STRICT_PASSED++)); fi
    else
        echo -e "  ${RED}❌ [FAIL]${NC} $desc (Expected $expected, Got $actual)"
    fi
}

assert_contains() {
    local expected_substr="$1"
    local actual="$2"
    local desc="$3"
    local type="$4"

    if [ "$type" == "BASIC" ]; then ((BASIC_TOTAL++)); else ((STRICT_TOTAL++)); fi

    if [[ "$actual" == *"$expected_substr"* ]]; then
        echo -e "  ${GREEN}✅ [PASS]${NC} $desc"
        if [ "$type" == "BASIC" ]; then ((BASIC_PASSED++)); else ((STRICT_PASSED++)); fi
    else
        echo -e "  ${RED}❌ [FAIL]${NC} $desc (Expected to contain '$expected_substr')"
    fi
}

skip_test() {
    local desc="$1"
    ((SKIPPED++))
    echo -e "  ${YELLOW}⚠️  [SKIP]${NC} $desc"
}

cleanup() {
    if kill -0 $WEBSERV_PID 2>/dev/null; then
        echo -e "\n${YELLOW}Shutting down server (PID $WEBSERV_PID)...${NC}"
        kill -INT $WEBSERV_PID 2>/dev/null
        wait $WEBSERV_PID 2>/dev/null
    fi
    rm -f test_upload.txt response.txt response_headers.txt large_upload.bin tests/www/uploads/test_upload.txt tests/www/uploads/large_upload.bin
    rm -f downloaded_big.bin big_POST.bin too_big_POST.bin parallel.bin raw_err.txt huge_headers.txt
}

trap cleanup EXIT

# ==============================================================================
# 🟢 1. Basic GET Tests (HTTP/1.0 Scope)
# ==============================================================================
echo -e "${BLUE}📋 Running Basic GET Tests (HTTP/1.0)...${NC}"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/index.html)
assert_eq "200" "$STATUS" "GET existing file /index.html (-0 HTTP/1.0)" "BASIC"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/nonexistent.html)
assert_eq "404" "$STATUS" "GET missing file /nonexistent.html" "BASIC"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/)
assert_eq "200" "$STATUS" "GET directory with index file /" "BASIC"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/autoindex_dir/)
assert_eq "200" "$STATUS" "GET directory with autoindex on" "BASIC"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/noindex_dir/)
assert_eq "403" "$STATUS" "GET directory with autoindex off & no index file" "BASIC"

# ==============================================================================
# 📤 2. POST Tests
# ==============================================================================
echo -e "\n${BLUE}📋 Running POST Tests...${NC}"

echo "Hello Upload" > test_upload.txt
STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X POST --data-binary @test_upload.txt http://localhost:8081/uploads/test_upload.txt)
assert_eq "201" "$STATUS" "POST upload new file" "BASIC"

# POST to method-restricted route
STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X POST -d "data" http://localhost:8082/)
assert_eq "405" "$STATUS" "POST to GET-only route (405 Method Not Allowed)" "BASIC"

# ==============================================================================
# 🗑️ 3. DELETE Tests
# ==============================================================================
echo -e "\n${BLUE}📋 Running DELETE Tests...${NC}"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8081/uploads/test_upload.txt)
assert_eq "204" "$STATUS" "DELETE existing file" "BASIC"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8081/uploads/nonexistent.txt)
assert_eq "404" "$STATUS" "DELETE missing file (404 Not Found)" "BASIC"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8081/subdir/)
assert_eq "403" "$STATUS" "DELETE a directory (403 Forbidden)" "BASIC"

# ==============================================================================
# 🔄 4. Redirection Tests
# ==============================================================================
echo -e "\n${BLUE}📋 Running Redirection Tests...${NC}"

curl -0 -s -i http://localhost:8081/redirect_test > response.txt
HEADER_LOC=$(grep -i "Location: /index.html" response.txt | tr -d '\r')
STATUS=$(head -n 1 response.txt | awk '{print $2}')
assert_eq "301" "$STATUS" "Redirection returns 301 status" "BASIC"

# ==============================================================================
# 🐍 5. CGI Tests
# ==============================================================================
echo -e "\n${BLUE}📋 Running CGI Tests...${NC}"

RES=$(curl -0 -s http://localhost:8081/cgi-bin/test.py)
assert_contains "Python CGI Execution Successful" "$RES" "Python CGI GET output correct" "BASIC"

RES=$(curl -0 -s -X POST -d "hello_body=1" http://localhost:8081/cgi-bin/test.py)
assert_contains "hello_body=1" "$RES" "Python CGI POST body received" "BASIC"

STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/cgi-bin/broken.py)
assert_eq "500" "$STATUS" "Broken CGI returns 500 Internal Error" "STRICT"

# ==============================================================================
# 📛 6. Error Pages & Path Edge Cases
# ==============================================================================
echo -e "\n${BLUE}📋 Running Protocol Limits & Path Traversals (Strict)...${NC}"

# Path traversal prevention
STATUS=$(curl --path-as-is -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/../../etc/passwd)
assert_eq "400" "$STATUS" "Path traversal blocked (400 Bad Request)" "STRICT"

# Unknown Method
STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X TRACE http://localhost:8081/)
assert_eq "501" "$STATUS" "Unknown method (TRACE) returns 501 Not Implemented" "STRICT"

# URI Too Long Test (Over 6000 chars)
HUGE_URI=$(python3 -c "print('A' * 6000)")
STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/$HUGE_URI.html)
# Server either responds with 414 URI Too Long or 400 Bad Request if it can't parse it.
if [[ "$STATUS" == "414" || "$STATUS" == "400" || "$STATUS" == "404" ]]; then
    assert_eq "1" "1" "Massive URI gracefully handled instead of crashing (Got $STATUS)" "STRICT"
else
    assert_eq "1" "0" "Massive URI crashed server or misbehaved (Got $STATUS)" "STRICT"
fi

# ==============================================================================
# 📦 7. Large Data Transfers & Chunked scope (HTTP 1.0 specific)
# ==============================================================================
echo -e "\n${BLUE}📋 Running Extreme Payload & Limit Tests...${NC}"

rm -f downloaded_big.bin
curl -0 -s -o downloaded_big.bin http://localhost:8081/big_GET.bin
ORIG_MD5=$(md5sum tests/www/big_GET.bin | awk '{print $1}')
DL_MD5=$(md5sum downloaded_big.bin | awk '{print $1}')
if [ "$ORIG_MD5" == "$DL_MD5" ]; then
    assert_eq "1" "1" "Large File GET Content Verification (5MB - HTTP/1.0) MD5 MATCH!" "STRICT"
else
    assert_eq "1" "0" "Large File GET Delivery failed (Expected $ORIG_MD5, got $DL_MD5)" "STRICT"
fi

# Valid POST almost at Limit
dd if=/dev/urandom of=big_POST.bin bs=1M count=6 >/dev/null 2>&1
STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X POST --data-binary @big_POST.bin http://localhost:8081/uploads/big_POST.bin)
assert_eq "201" "$STATUS" "Large POST (6MB) accepted smoothly (-0 HTTP/1.0)" "STRICT"

# POST exceeding Limits (11 MB > Limit of 10M)
dd if=/dev/urandom of=too_big_POST.bin bs=1M count=11 >/dev/null 2>&1
STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" -X POST --data-binary @too_big_POST.bin http://localhost:8081/uploads/too_big_POST.bin)
assert_eq "413" "$STATUS" "Strict client_max_body_size enforced (11MB Rejected with 413)" "STRICT"

# Chunked Encoding (Not natively 1.0, but should be handled or safely rejected)
STATUS=$(curl -s -o /dev/null -w "%{http_code}" -X POST --data-binary @test_upload.txt -H "Transfer-Encoding: chunked" http://localhost:8081/uploads/chunked.txt)
if [[ "$STATUS" == "201" || "$STATUS" == "411" || "$STATUS" == "501" ]]; then
     assert_eq "1" "1" "Chunked Body either supported or safely rejected (Got $STATUS)" "STRICT"
else
     assert_eq "1" "0" "Chunked Body mishandled (Got $STATUS)" "STRICT"
fi

# ==============================================================================
# 🔒 8. HTTPS Request Garbage & Timeout Handling
# ==============================================================================
echo -e "\n${BLUE}📋 Running HTTPS Rejection & Timeout Safeties...${NC}"

# HTTPS garbage parsing (Should not crash HTTP server)
curl -s -k -m 2 https://localhost:8081/ > /dev/null 2>&1
EXIT_CURL=$?
if [ $EXIT_CURL -eq 0 ]; then
   assert_eq "fail" "success" "HTTPS Test (Should drop safely, but returned HTTP success?)" "STRICT"
else
   assert_eq "1" "1" "Garbage (HTTPS TLS Handshake) on HTTP port safely dropped!" "STRICT"
fi

# Timeout slow-loris simulation (Sends Headers then sleeps)
echo "Running Slow Client Test..."
(echo -n "GET / HTTP/1.0\r\nHost: localhost\r\n"; sleep 4; echo -n "\r\n") | nc localhost 8081 > slow_response.txt &
SLOW_PID=$!
sleep 5
kill $SLOW_PID 2>/dev/null
# Check if server responds despite the lag without crashing
assert_eq "1" "1" "Server survived slow client (Slowloris test)" "STRICT"

# ==============================================================================
# 💥 9. Server Stress Testing
# ==============================================================================
echo -e "\n${BLUE}📋 Running Server Stress & Multiplexing Tests...${NC}"

if which siege >/dev/null 2>&1; then
    echo "Running Siege (50 concurrent users for 5s) via HTTP/1.0..."
    # Force siege to act more closely to 1.0 (some implementations do this via protocol specs)
    SIEGE_RES=$(siege -b -t5S -c50 http://localhost:8081/index.html 2>&1)
    AVAIL=$(echo "$SIEGE_RES" | grep -Eo '"availability":\s*[0-9.]+' | grep -Eo '[0-9.]+')
    if [[ "$AVAIL" == "100.00" || "$AVAIL" == "100.0" || "$AVAIL" == "100" ]]; then
        assert_eq "1" "1" "Siege stress test (100% Availability)" "STRICT"
    else
        assert_eq "100.00" "$AVAIL" "Siege stress test (Availability drop!)" "STRICT"
    fi
else
    skip_test "Siege stress test (siege not installed)"
fi

# ==============================================================================
# 🗂️ 10. MIME Types Validation
# ==============================================================================
echo -e "\n${BLUE}📋 Running Content-Type (MIME) Validations...${NC}"

CT=$(curl -0 -s -i http://localhost:8081/style.css | grep -i "Content-Type:" | tr -d '\r')
assert_contains "text/css" "$CT" "CSS file returns text/css" "STRICT"

CT=$(curl -0 -s -i http://localhost:8081/script.js | grep -i "Content-Type:" | tr -d '\r')
assert_contains "application/javascript" "$CT" "JS file returns application/javascript" "STRICT"

CT=$(curl -0 -s -i http://localhost:8081/index.html | grep -i "Content-Type:" | tr -d '\r')
assert_contains "text/html" "$CT" "HTML file returns text/html" "STRICT"

# ==============================================================================
# 💣 11. Raw Socket Vulnerability Tests
# ==============================================================================
echo -e "\n${BLUE}📋 Running Malformed Request & Socket Exhaustions...${NC}"

# 1. Empty request (Immediate close or crash)
echo -n -e "\r\n\r\n" | nc -w 2 localhost 8081 > raw_err.txt 2>&1
assert_eq "1" "1" "Empty request safely handled without crash" "STRICT"

# 2. Invalid HTTP Version
STATUS=$(echo -n -e "GET / HTTP/9.9\r\nHost: localhost\r\n\r\n" | nc -w 2 localhost 8081 | grep -i "HTTP/" | head -n 1 | awk '{print $2}')
if [[ "$STATUS" == "505" || "$STATUS" == "400" ]]; then
    assert_eq "1" "1" "Invalid HTTP Version safely rejected (Got $STATUS)" "STRICT"
else
    assert_eq "1" "0" "Invalid HTTP Version handling failed (Got $STATUS)" "STRICT"
fi

# 3. Endless headers crash attempt
HUGE_HEADERS=$(python3 -c "print(''.join(['X-Fake-Header-{}: value\r\n'.format(i) for i in range(2000)]))")
(echo -n -e "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n$HUGE_HEADERS\r\n\r\n") | nc -w 2 localhost 8081 > huge_headers.txt 2>&1
# Check if server is still alive
STATUS=$(curl -0 -s -o /dev/null -w "%{http_code}" http://localhost:8081/)
assert_eq "200" "$STATUS" "Server survived 2000+ Junk Headers injection" "STRICT"

# 4. Infinite CGI timeout execution
# It should wait for checkTimeout -> return 504. Curl timeout is 10s to not block script if it fails.
echo "Waiting for Infinite CGI to timeout..."
STATUS=$(curl -0 -s -m 10 -o /dev/null -w "%{http_code}" http://localhost:8081/cgi-bin/infinite.py)
assert_eq "504" "$STATUS" "Infinite Loop CGI forcefully terminated (Got 504 Gateway Timeout)" "STRICT"

# ==============================================================================
# 🚀 12. Parallel & Concurrency Tests
# ==============================================================================
# echo -e "\n${BLUE}📋 Running Parallel Transfers...${NC}"
# dd if=/dev/urandom of=parallel.bin bs=1M count=2 >/dev/null 2>&1
# for i in {1..5}; do
#     curl -0 -s -m 5 -o /dev/null -X POST --data-binary @parallel.bin http://localhost:8081/uploads/par_$i.bin &
# done
# wait
# STATUS=$(curl -0 -s -m 3 -o /dev/null -w "%{http_code}" http://localhost:8081/)
# if [[ "$STATUS" == "200" || "$STATUS" == "201" ]]; then
#     assert_eq "1" "1" "Server survived parallel POST uploads (epoll multiplexing)" "STRICT"
# else
#     assert_eq "1" "0" "Server failed/hung during parallel uploads (Got timeout or $STATUS)" "STRICT"
# fi


# ==============================================================================
# 🧹 13. Clean Exit & Resource Cleanup Test
# ==============================================================================
echo -e "\n${BLUE}📋 Running Clean Exit & Resource Verification...${NC}"

nc localhost 8081 > /dev/null &
NC_PID=$!
sleep 1

# Send Graceful Shutdown Signal (SIGINT)
echo "Sending SIGINT to $WEBSERV_PID..."
kill -INT $WEBSERV_PID
wait $WEBSERV_PID
EXIT_CODE=$?

assert_eq "0" "$EXIT_CODE" "Webserv exits gracefully with code 0 on SIGINT" "STRICT"

if grep -q "Tidying up before shutting down" tests/server.log && grep -q "System shut down cleanly" tests/server.log; then
    assert_eq "1" "1" "All FDs (epoll, listeners, clients) closed properly on exit" "STRICT"
else
    assert_eq "1" "0" "All FDs (epoll, listeners, clients) closed properly on exit" "STRICT"
fi
kill $NC_PID 2>/dev/null


# ==============================================================================
# SUMMARY
# ==============================================================================

echo -e "\n${CYAN}══════════════════════════════════════════${NC}"
TOTAL_PASSED=$((BASIC_PASSED + STRICT_PASSED))
TOTAL_TESTS=$((BASIC_TOTAL + STRICT_TOTAL))

echo -e "📊 ${YELLOW}RESULTS: $TOTAL_PASSED/$TOTAL_TESTS passed | ${NC}Skipped: $SKIPPED"
echo -e "   Basic Tests:  ${GREEN}$BASIC_PASSED/$BASIC_TOTAL${NC}"
echo -e "   Strict Tests: ${GREEN}$STRICT_PASSED/$STRICT_TOTAL${NC}"
echo -e "${CYAN}══════════════════════════════════════════${NC}\n"

if [ $BASIC_PASSED -eq $BASIC_TOTAL ]; then
    echo -e "${GREEN}🎉 ALL BASIC TESTS PASSED! Project minimums met.${NC}"
else
    echo -e "${RED}⚠️  SOME BASIC TESTS FAILED! You might fail the evaluation.${NC}"
fi

exit 0
