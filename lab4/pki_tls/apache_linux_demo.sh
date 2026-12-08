#!/usr/bin/env bash
# Runs a PRIVATE Apache instance (ports 8443/8080, own directory) that loads the SAME
# apache_lab4_ssl.conf used on Windows - lets you do the TLS task on Ubuntu without touching
# the system Apache.   usage: apache_linux_demo.sh start|stop|status
# Needs:  sudo apt install apache2   (the system service may stay disabled)
set -euo pipefail
cd "$(dirname "$0")"
R="${LAB4_APACHE_DIR:-$PWD/apache_run}"
BIN=$(command -v apache2 || command -v httpd || true)
[[ -n "$BIN" ]] || { echo "apache2 not found: sudo apt install apache2"; exit 2; }
MODS=""; for d in /usr/lib/apache2/modules /usr/lib64/httpd/modules /usr/lib/httpd/modules; do [[ -d "$d" ]] && { MODS="$d"; break; }; done
[[ -n "$MODS" ]] || { echo "Apache modules directory not found"; exit 2; }
case "${1:-start}" in
  start)
    [[ -f out/server.key ]] || bash gen_local_pki.sh >/dev/null
    mkdir -p "$R"/{conf/tls,logs,htdocs,run}; ln -sfn "$MODS" "$R/modules"
    cp out/fullchain.pem out/server.key out/ca.crt "$R/conf/tls/"
    echo "<h1>Lab4 TLS OK (Apache, ECDSA P-256)</h1>" > "$R/htdocs/index.html"
    cp apache_lab4_ssl.conf "$R/conf/lab4-ssl.conf"
    USERLINES=""; if [[ $EUID -eq 0 ]]; then USERLINES=$'User www-data\nGroup www-data'; chown -R www-data "$R/logs" "$R/run"; chmod 644 "$R/conf/tls/server.key"; chmod a+rX -R "$R"; else chmod 600 "$R/conf/tls/server.key"; fi
    cat > "$R/conf/httpd.conf" <<CONF
Define SRVROOT "$R"
ServerRoot "\${SRVROOT}"
Define LAB4_TLS_PORT 8443
Define LAB4_HTTP_PORT 8080
Listen 8080
PidFile "\${SRVROOT}/run/httpd.pid"
LoadModule mpm_event_module modules/mod_mpm_event.so
LoadModule authz_core_module modules/mod_authz_core.so
LoadModule alias_module modules/mod_alias.so
LoadModule dir_module modules/mod_dir.so
LoadModule mime_module modules/mod_mime.so
TypesConfig /etc/mime.types
$USERLINES
ServerName localhost
ErrorLog "\${SRVROOT}/logs/error.log"
<Directory "\${SRVROOT}/htdocs">
  Require all granted
</Directory>
Include conf/lab4-ssl.conf
CONF
    "$BIN" -f "$R/conf/httpd.conf" -t
    "$BIN" -f "$R/conf/httpd.conf" -k start
    echo "HTTPS on https://localhost:8443/  -> bash pki_tls/tls_check.sh localhost 8443 pki_tls/out/ca.crt"
    ;;
  stop)   "$BIN" -f "$R/conf/httpd.conf" -k stop ;;
  status) [[ -f "$R/run/httpd.pid" ]] && kill -0 "$(cat "$R/run/httpd.pid")" 2>/dev/null && echo running || echo stopped ;;
  *) echo "usage: $0 start|stop|status"; exit 1 ;;
esac
