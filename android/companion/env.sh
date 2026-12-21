SDK=${SDK:-"$HOME/.local/f30sdk"}
jdk=$HOME/.local/opt/jdk-25.0.5.1+2
if [[ -d "$jdk" ]]; then export PATH="$jdk/bin:$PATH"; fi
JSCH_JAR=${JSCH_JAR:-"$SDK/jsch.jar"}
JSON_JAR=${JSON_JAR:-"$SDK/json.jar"}
ANDROID_JAR=${ANDROID_JAR:-"$SDK/android-37.0/android.jar"}
BT=${BT:-"$SDK/android-16"}
