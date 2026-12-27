#!/usr/bin/env bash

BASE="${BASE:-http://127.0.0.1:8080}"
fails=0
BODY=""
STATUS=""

call() {
    local method="$1" path="$2" token="$3" data="$4"
    local args=(-s -o /tmp/smoke_progress_body -w "%{http_code}" -X "$method" "$BASE$path")
    [ -n "$token" ] && args+=(-H "Authorization: Bearer $token")
    [ -n "$data" ] && args+=(-H "Content-Type: application/json" -d "$data")
    STATUS=$(curl "${args[@]}")
    BODY=$(cat /tmp/smoke_progress_body)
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

U1="progress$RANDOM"
U2="progress$RANDOM"
U3="progress$RANDOM"

# Users and authentication
call POST /auth/signup "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "signup owner" 201
call POST /auth/signup "" "{\"username\":\"$U2\",\"password\":\"secret123\"}"; expect "signup member" 201
call POST /auth/signup "" "{\"username\":\"$U3\",\"password\":\"secret123\"}"; expect "signup outsider" 201

call POST /auth/login "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "login owner" 200
T1=$(field token)
call POST /auth/login "" "{\"username\":\"$U2\",\"password\":\"secret123\"}"; expect "login member" 200
T2=$(field token)
call POST /auth/login "" "{\"username\":\"$U3\",\"password\":\"secret123\"}"; expect "login outsider" 200
T3=$(field token)

# Room and membership
call POST /rooms "$T1" "{\"name\":\"Progress Room $RANDOM\"}"; expect "create room" 201
RID=$(field roomId)
printf 'RID=%s\nU2=%s\n' "$RID" "$U2" > /tmp/srag-progress-test.env
CODE=$(field joinCode)
call POST "/rooms/$RID/join" "$T2" "{\"code\":\"$CODE\"}"; expect "member joins room" 200

# Upload event and feed
TEXT="Binary search trees store values in sorted order. AVL trees use rotations to maintain balance."
call POST "/rooms/$RID/docs" "$T1" "{\"title\":\"notes$RANDOM.md\",\"text\":\"$TEXT\"}"; expect "upload notes" 201

call GET "/rooms/$RID/feed" "$T2" ""; expect "room feed" 200
echo "$BODY" | grep -q '"type":"upload"' || { echo "FAIL  upload event missing"; fails=$((fails + 1)); }
LAST=$(field last)

call GET "/rooms/$RID/feed?since=$LAST" "$T2" ""; expect "feed pagination" 200
echo "$BODY" | grep -q '"events":\[\]' || { echo "FAIL  expected empty feed page"; fails=$((fails + 1)); }

call GET "/rooms/$RID/feed?since=abc" "$T2" ""; expect "invalid feed cursor" 400
call GET "/rooms/$RID/feed" "$T3" ""; expect "outsider feed forbidden" 403
call GET "/rooms/$RID/feed" "" ""; expect "feed without token" 401

# Ask event
call POST "/rooms/$RID/ask" "$T1" '{"question":"What is a binary search tree?"}'; expect "ask question" 200

# Quiz, points and leaderboard
call POST "/rooms/$RID/quiz" "$T2" '{"count":3}'; expect "create quiz" 201
QID=$(field quizId)

if [ "$STATUS" = "201" ] && [ -n "$QID" ]; then
    call POST "/quiz/$QID/submit" "$T2" '{"answers":[0,0,0]}'
    expect "submit quiz" 200
    echo "$BODY" | grep -q '"points":' || { echo "FAIL  quiz points missing"; fails=$((fails + 1)); }
fi

call GET "/rooms/$RID/feed" "$T1" ""; expect "feed after quiz" 200
echo "$BODY" | grep -q '"type":"quiz"' || { echo "FAIL  quiz event missing"; fails=$((fails + 1)); }

call GET "/rooms/$RID/leaderboard" "$T1" ""; expect "leaderboard" 200
echo "$BODY" | grep -q "\"username\":\"$U2\"" || { echo "FAIL  member missing from leaderboard"; fails=$((fails + 1)); }
echo "$BODY" | grep -q '"rank":1' || { echo "FAIL  leaderboard rank missing"; fails=$((fails + 1)); }

call GET "/rooms/$RID/leaderboard?top=0" "$T1" ""; expect "reject zero leaderboard limit" 400
call GET "/rooms/$RID/leaderboard" "$T3" ""; expect "outsider leaderboard forbidden" 403
call GET "/rooms/$RID/leaderboard" "$T1" ""; expect "leaderboard member without points" 200

# Personal progress
call GET "/me/progress" "$T1" ""; expect "all-room progress" 200
echo "$BODY" | grep -q '"mastery":\[' || { echo "FAIL  mastery missing"; fails=$((fails + 1)); }
echo "$BODY" | grep -q '"history":\[' || { echo "FAIL  history missing"; fails=$((fails + 1)); }
echo "$BODY" | grep -q '"type":"question"' || { echo "FAIL  question history missing"; fails=$((fails + 1)); }

call GET "/me/progress?room=$RID" "$T2" ""; expect "single-room progress" 200
call GET "/me/progress?room=$RID&from=0&to=5" "$T2" ""; expect "empty historical range" 200
echo "$BODY" | grep -q '"history":\[\]' || { echo "FAIL  expected empty historical history"; fails=$((fails + 1)); }

call GET "/me/progress?from=9&to=1" "$T1" ""; expect "invalid progress range" 400
call GET "/me/progress?room=$RID" "$T3" ""; expect "outsider progress forbidden" 403
call GET "/me/progress?room=99999" "$T1" ""; expect "missing progress room" 404
call GET "/me/progress" "" ""; expect "progress without token" 401

if [ "$fails" -eq 0 ]; then
    echo "ALL PROGRESS SMOKE CHECKS PASSED"
else
    echo "$fails CHECK(S) FAILED"
    exit 1
fi
