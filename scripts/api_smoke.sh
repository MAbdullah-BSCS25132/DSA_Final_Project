#!/usr/bin/env bash

BASE="${BASE:-http://127.0.0.1:8080}"
fails=0
BODY=""
STATUS=""

call() {
    local method="$1" path="$2" token="$3" data="$4"
    local args=(-s -o /tmp/smoke_body -w "%{http_code}" -X "$method" "$BASE$path")
    [ -n "$token" ] && args+=(-H "Authorization: Bearer $token")
    [ -n "$data" ] && args+=(-H "Content-Type: application/json" -d "$data")
    STATUS=$(curl "${args[@]}")
    BODY=$(cat /tmp/smoke_body)
}

expect() {
    if [ "$STATUS" = "$2" ]; then
        echo "ok    $1 ($STATUS)"
    else
        echo "FAIL  $1: expected $2, got $STATUS: $BODY"
        fails=$((fails + 1))
    fi
}

field() {
    echo "$BODY" | sed -n "s/.*\"$1\":\"\{0,1\}\([^\",}]*\)\"\{0,1\}.*/\1/p"
}

U1="smoke$RANDOM"
U2="smoke$RANDOM"
U3="smoke$RANDOM"

# Authentication
call POST /auth/signup "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "signup" 201
call POST /auth/signup "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "signup duplicate" 409
call POST /auth/signup "" "{\"username\":\"ab\",\"password\":\"x\"}"; expect "signup bad input" 400
call POST /auth/signup "" "not json"; expect "signup bad json" 400
call POST /auth/signup "" "{\"username\":\"$U2\",\"password\":\"secret123\"}"; expect "signup second user" 201
call POST /auth/signup "" "{\"username\":\"$U3\",\"password\":\"secret123\"}"; expect "signup outsider" 201

call POST /auth/login "" "{\"username\":\"$U1\",\"password\":\"wrongpass\"}"; expect "login wrong password" 401
call POST /auth/login "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "login" 200
T1=$(field token)

call POST /auth/login "" "{\"username\":\"$U2\",\"password\":\"secret123\"}"; expect "login second user" 200
T2=$(field token)

call POST /auth/login "" "{\"username\":\"$U3\",\"password\":\"secret123\"}"; expect "login outsider" 200
T3=$(field token)

call GET /rooms "" ""; expect "rooms without token" 401
call GET /rooms "badtoken" ""; expect "rooms with bad token" 401

# Rooms
ROOM="Smoke Room $RANDOM"
call POST /rooms "$T1" "{\"name\":\"$ROOM\"}"; expect "create room" 201
RID=$(field roomId)
CODE=$(field joinCode)

call POST /rooms "$T1" "{\"name\":\"$ROOM\"}"; expect "create room duplicate" 409
call POST /rooms "$T1" "{\"name\":\"x\"}"; expect "create room bad name" 400

call GET "/rooms?q=smoke" "$T2" ""; expect "browse rooms by prefix" 200
echo "$BODY" | grep -q "\"name\":\"$ROOM\"" || { echo "FAIL  room missing from browse list"; fails=$((fails + 1)); }

call POST "/rooms/$RID/join" "$T2" "{\"code\":\"WRONG1\"}"; expect "join wrong code" 403
call POST "/rooms/$RID/join" "$T2" "{\"code\":\"$CODE\"}"; expect "join" 200
call POST "/rooms/$RID/join" "$T2" "{\"code\":\"$CODE\"}"; expect "join twice" 409
call POST "/rooms/99999/join" "$T2" "{\"code\":\"$CODE\"}"; expect "join missing room" 404

call GET /rooms "$T2" ""; expect "browse as member" 200
echo "$BODY" | grep -q "\"memberCount\":2" || { echo "FAIL  expected memberCount 2"; fails=$((fails + 1)); }

# Document listing and permissions
call GET "/rooms/$RID/docs" "$T1" ""; expect "list empty documents" 200
call GET "/rooms/$RID/docs" "$T3" ""; expect "outsider cannot list documents" 403

# Upload documents
TEXT1="AVL trees maintain balanced search paths. Rotations restore balance after insertion and deletion. This document explains AVL tree operations and balancing."
call POST "/rooms/$RID/docs" "$T1" "{\"title\":\"avl.md\",\"text\":\"$TEXT1\"}"; expect "upload first document" 201
D1=$(field docId)
C1=$(field firstChunk)

TEXT2="Binary search trees store values in sorted order. Searching follows left and right child links. This document explains binary search tree traversal."
call POST "/rooms/$RID/docs" "$T2" "{\"title\":\"trees.txt\",\"text\":\"$TEXT2\"}"; expect "member uploads document" 201
D2=$(field docId)

call GET "/rooms/$RID/docs" "$T1" ""; expect "list documents" 200
echo "$BODY" | grep -q "\"title\":\"avl.md\"" || { echo "FAIL  first document missing"; fails=$((fails + 1)); }
echo "$BODY" | grep -q "\"title\":\"trees.txt\"" || { echo "FAIL  second document missing"; fails=$((fails + 1)); }

call GET "/rooms/$RID/docs?sort=date" "$T1" ""; expect "sort documents by date" 200
call GET "/rooms/$RID/docs?sort=size" "$T1" ""; expect "sort documents by size" 200
call GET "/rooms/$RID/docs?sort=invalid" "$T1" ""; expect "invalid document sort" 400

# Chunk endpoints
call GET "/docs/$D1/chunks/0" "$T1" ""; expect "read first document chunk" 200
call GET "/docs/$D1/chunks/999" "$T1" ""; expect "read missing chunk" 404

call GET "/chunks/$C1/related?max=3" "$T1" ""; expect "related chunks" 200
call GET "/chunks/$C1/related?max=11" "$T1" ""; expect "related invalid max" 400

# Document permission checks
call DELETE "/docs/$D1" "$T2" ""; expect "member cannot delete another user's document" 403
call GET "/docs/$D1/chunks/0" "$T3" ""; expect "outsider cannot read document chunk" 403

# Delete and undo
call DELETE "/docs/$D1" "$T1" ""; expect "delete document" 200
call GET "/rooms/$RID/docs" "$T1" ""; expect "list after delete" 200
echo "$BODY" | grep -q "\"title\":\"avl.md\"" && { echo "FAIL  deleted document still listed"; fails=$((fails + 1)); }

call POST "/docs/undo-delete" "$T1" "{}"; expect "undo document deletion" 200
call GET "/rooms/$RID/docs" "$T1" ""; expect "list after undo" 200
echo "$BODY" | grep -q "\"title\":\"avl.md\"" || { echo "FAIL  restored document missing"; fails=$((fails + 1)); }
# Ask endpoint: answer, cache hit, and rate limit
ASK="What is an AVL tree?"

call POST "/rooms/$RID/ask" "$T1" "{\"question\":\"$ASK\"}"; expect "ask question" 200
echo "$BODY" | grep -q '"answer":' || { echo "FAIL  ask answer missing"; fails=$((fails + 1)); }
echo "$BODY" | grep -q '"cached":false' || { echo "FAIL  first ask should not be cached"; fails=$((fails + 1)); }

call POST "/rooms/$RID/ask" "$T1" "{\"question\":\"  what is an avl tree?  \"}"; expect "ask cache hit" 200
echo "$BODY" | grep -q '"cached":true' || { echo "FAIL  repeated ask should be cached"; fails=$((fails + 1)); }

call POST "/rooms/$RID/ask" "$T3" "{\"question\":\"$ASK\"}"; expect "outsider cannot ask" 403
call POST "/rooms/$RID/ask" "$T1" "{\"question\":\"\"}"; expect "empty ask rejected" 400

# Quiz creation and submission
call POST "/rooms/$RID/quiz" "$T1" "{\"count\":3}"; expect "create quiz" 201
QID=$(field quizId)

echo "$BODY" | grep -q '"questions":\[' || { echo "FAIL  quiz questions missing"; fails=$((fails + 1)); }
echo "$BODY" | grep -q '"correct"' && { echo "FAIL  quiz exposed correct answers"; fails=$((fails + 1)); }

call POST "/quiz/$QID/submit" "$T1" '{"answers":[0,0,0]}'; expect "submit quiz" 200
EXPECTED_SCORE=$(echo "$BODY" | grep -o '"correct":true' | wc -l)
echo "$BODY" | grep -q "\"score\":$EXPECTED_SCORE" || { echo "FAIL  quiz score does not match correct answers"; fails=$((fails + 1)); }
echo "$BODY" | grep -q '"total":3' || { echo "FAIL  quiz total should be 3"; fails=$((fails + 1)); }

call POST "/quiz/$QID/submit" "$T1" '{"answers":[0,0,0]}'; expect "reject duplicate quiz submission" 409
call POST "/quiz/$QID/submit" "$T2" '{"answers":[0,0,0]}'; expect "reject quiz submission by another user" 403

# Join code and room deletion
call GET /rooms "$T2" ""; expect "browse with join codes" 200
echo "$BODY" | grep -q "\"joinCode\":\"$CODE\"" || { echo "FAIL  member cannot see the join code"; fails=$((fails + 1)); }
call GET /rooms "$T3" ""; expect "browse as outsider" 200
echo "$BODY" | grep -q "\"joinCode\":\"$CODE\"" && { echo "FAIL  outsider can see the join code"; fails=$((fails + 1)); }

call DELETE "/docs/$D1" "$T1" ""; expect "delete document before its room" 200
call DELETE "/rooms/$RID" "$T2" ""; expect "member cannot delete room" 403
call DELETE "/rooms/$RID" "$T1" ""; expect "owner deletes room" 200
call DELETE "/rooms/$RID" "$T1" ""; expect "delete room twice" 404
call GET "/rooms/$RID/docs" "$T1" ""; expect "deleted room has no documents page" 404
call GET "/docs/$D2/chunks/0" "$T1" ""; expect "documents went with the room" 404
call POST "/docs/undo-delete" "$T1" "{}"; expect "cannot restore into a deleted room" 404
call POST "/rooms/$RID/join" "$T3" "{\"code\":\"$CODE\"}"; expect "cannot join deleted room" 404
call POST /rooms "$T1" "{\"name\":\"$ROOM\"}"; expect "deleted room's name is free" 201
call DELETE "/rooms/$(field roomId)" "$T1" ""; expect "clean up" 200

# Logout and CORS
call POST /auth/logout "$T2" "{}"; expect "logout" 200
call GET /rooms "$T2" ""; expect "token dead after logout" 401

curl -s -o /dev/null -D /tmp/smoke_headers -X OPTIONS "$BASE/rooms" \
    -H "Origin: http://example.com" \
    -H "Access-Control-Request-Method: GET"

grep -qi "access-control-allow-origin" /tmp/smoke_headers \
    && echo "ok    CORS preflight" \
    || { echo "FAIL  CORS headers missing"; fails=$((fails + 1)); }

if [ "$fails" -eq 0 ]; then
    echo "ALL SMOKE CHECKS PASSED"
else
    echo "$fails CHECK(S) FAILED"
    exit 1
fi
