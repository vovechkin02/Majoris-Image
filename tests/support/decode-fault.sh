# Test-only launcher fragment. Preserve all sandbox arguments except the
# selected worker bind source for forced native-missing decode/probe fixtures.
if [[ -n ${IMAGEKIT_TEST_DECODE_FAULT:-} && $# -ge 6 ]]; then
    arguments=("$@")
    count=${#arguments[@]}
    if [[ ${arguments[count-6]} == /worker &&
        ( ${arguments[count-5]} == decode || ${arguments[count-5]} == probe ) ]]; then
        for ((index=0; index+2<count; index++)); do
            if [[ ${arguments[index]} == --ro-bind && ${arguments[index+2]} == /worker ]]; then
                arguments[index+1]=$IMAGEKIT_TEST_DECODE_FAULT
                break
            fi
        done
        set -- "${arguments[@]}"
    fi
fi
