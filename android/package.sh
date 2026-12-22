# Runs a command and shows what it printed only when it failed
quiet() { local log; log="$(mktemp)"; if "$@" > "$log" 2>&1; then rm -f "$log"; else cat "$log"; rm -f "$log"; return 1; fi; }

# package DIR [RES] [ASSETS]: DIR/AndroidManifest.xml + DIR/src/**.java -> signed DIR/app.apk. Used by build.sh.
package() {
  local d="$1" res="${2:-}" assets="${3:-}" extra=()
  mkdir -p "$d/gen" "$d/classes"
  if [ -n "$res" ]; then aapt2 compile --dir "$res" -o "$d/res.zip"; extra+=("$d/res.zip"); fi
  if [ -n "$assets" ] && [ -d "$assets" ]; then extra+=(-A "$assets"); fi
  aapt2 link -I "$PLATFORM" --manifest "$d/AndroidManifest.xml" --java "$d/gen" -o "$d/raw.apk" "${extra[@]}"
  # dx knows Java 8 class files; lambdas would need classes that Android does not have
  find "$d/src" "$d/gen" -name '*.java' > "$d/files"
  quiet javac -nowarn -Xlint:-options -encoding UTF-8 --release 8 -classpath "$PLATFORM" -d "$d/classes" @"$d/files"
  if grep -rlq LambdaMetafactory "$d/classes"; then echo "error: lambdas and method references do not work with dx:"; grep -rl LambdaMetafactory "$d/classes"; return 1; fi
  quiet dalvik-exchange --dex --min-sdk-version=26 --output="$d/classes.dex" "$d/classes"
  (cd "$d" && zip -q raw.apk classes.dex)
  zipalign -f 4 "$d/raw.apk" "$d/aligned.apk"
  local key="${FD_KEYSTORE:-}" pass="${FD_KEYSTORE_PASS:-}"
  if [ -z "$key" ]; then
    key=build/debug.jks; pass=throwaway
    [ -f "$key" ] || keytool -genkeypair -storetype PKCS12 -keystore "$key" -storepass "$pass" -alias debug -keyalg RSA -keysize 2048 -validity 3650 -dname CN=Debug 2>/dev/null
  fi
  FD_PASS="$pass" quiet apksigner sign --ks "$key" --ks-pass env:FD_PASS --out "$d/app.apk" "$d/aligned.apk"
  quiet apksigner verify "$d/app.apk"
}
