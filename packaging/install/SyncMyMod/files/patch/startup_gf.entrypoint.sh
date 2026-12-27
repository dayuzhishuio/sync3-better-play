# ----- BEGIN FORDBETTERPLAY ENTRYPOINT -----
# Version: 1.0.0-ag
if [ -x /fs/rwdata/fbp/bin/fbp-navd ]; then
    rm -f /fs/rwdata/fbp/navd.lock
    echo "startup attempt $(date)" >>/fs/rwdata/fbp/navd.out
    LD_LIBRARY_PATH=/fs/rwdata/fbp/lib:$LD_LIBRARY_PATH \
        /fs/rwdata/fbp/bin/fbp-navd >>/fs/rwdata/fbp/navd.out 2>&1 &
    fbp_navd_pid=$!
    (
        sleep 2
        if ! kill -0 "${fbp_navd_pid}" 2>/dev/null; then
            echo "startup retry after failed attempt" >>/fs/rwdata/fbp/navd.out
            rm -f /fs/rwdata/fbp/navd.lock
            LD_LIBRARY_PATH=/fs/rwdata/fbp/lib:$LD_LIBRARY_PATH \
                /fs/rwdata/fbp/bin/fbp-navd >>/fs/rwdata/fbp/navd.out 2>&1 &
            fbp_navd_retry_pid=$!
            sleep 2
            kill -0 "${fbp_navd_retry_pid}" 2>/dev/null ||
                echo "startup failed after retry" >>/fs/rwdata/fbp/navd.out
        fi
    ) &
fi
# ----- END FORDBETTERPLAY ENTRYPOINT -----
