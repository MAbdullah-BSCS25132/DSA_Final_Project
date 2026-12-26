#!/usr/bin/env bash
BASE="${BASE:-http://127.0.0.1:8080}"
fails=0
BODY=""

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

call POST /auth/signup "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "signup" 201
call POST /auth/signup "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "signup duplicate" 409
call POST /auth/signup "" "{\"username\":\"ab\",\"password\":\"x\"}"; expect "signup bad input" 400
call POST /auth/signup "" "not json"; expect "signup bad json" 400
call POST /auth/signup "" "{\"username\":\"$U2\",\"password\":\"secret123\"}"; expect "signup second user" 201

call POST /auth/login "" "{\"username\":\"$U1\",\"password\":\"wrongpass\"}"; expect "login wrong password" 401
call POST /auth/login "" "{\"username\":\"$U1\",\"password\":\"secret123\"}"; expect "login" 200
T1=$(field token)
call POST /auth/login "" "{\"username\":\"$U2\",\"password\":\"secret123\"}"; expect "login second user" 200
T2=$(field token)

call GET /rooms "" ""; expect "rooms without token" 401
call GET /rooms "badtoken" ""; expect "rooms with bad token" 401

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

call POST /auth/logout "$T2" "{}"; expect "logout" 200
call GET /rooms "$T2" ""; expect "token dead after logout" 401

curl -s -o /dev/null -D /tmp/smoke_headers -X OPTIONS "$BASE/rooms" -H "Origin: http://example.com" -H "Access-Control-Request-Method: GET"
grep -qi "access-control-allow-origin" /tmp/smoke_headers && echo "ok    CORS preflight" || { echo "FAIL  CORS headers missing"; fails=$((fails + 1)); }

if [ "$fails" -eq 0 ]; then echo "ALL SMOKE CHECKS PASSED"; else echo "$fails CHECK(S) FAILED"; exit 1; fi
