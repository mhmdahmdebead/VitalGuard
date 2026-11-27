# Creating the TLS certificates

VitalGuard uses its **own certificate authority (CA)**. The broker shows a certificate signed by this CA, and the ESP32 boards trust **only** this CA (`net.setCACert(CA_CERT)`), so a fake broker is rejected.

> ⚠️ **Never upload `ca.key` or `server.key`.** They are private keys. `.gitignore` already blocks `*.key`.

## Files

| File | Secret? | Used by |
|---|---|---|
| `ca.crt` | No (public) | Mosquitto, and pasted into `ca_cert.h` on both boards |
| `ca.key` | **Yes** | Only to sign certificates |
| `server.crt` | No | Mosquitto (the broker's "ID card") |
| `server.key` | **Yes** | Mosquitto (proves it owns `server.crt`) |

## Commands (Windows Command Prompt, one command per line)

```bat
mkdir C:\vitalguard\certs
cd /d C:\vitalguard\certs

:: 1. The CA: private key + self-signed certificate (825 days)
openssl genrsa -out ca.key 2048
openssl req -x509 -new -key ca.key -sha256 -days 825 -subj "/CN=VitalGuard Root CA/O=VitalGuard" -out ca.crt

:: 2. The server: private key + certificate signing request
openssl genrsa -out server.key 2048
openssl req -new -key server.key -subj "/CN=192.168.1.4/O=VitalGuard" -out server.csr

:: 3. The addresses the certificate is valid for (change the IPs to yours)
echo basicConstraints=CA:FALSE> server.ext
echo keyUsage=digitalSignature,keyEncipherment>> server.ext
echo extendedKeyUsage=serverAuth>> server.ext
echo subjectAltName=IP:192.168.1.4,IP:127.0.0.1,DNS:192.168.1.4,DNS:localhost>> server.ext

:: 4. The CA signs the server certificate
openssl x509 -req -in server.csr -CA ca.crt -CAkey ca.key -CAcreateserial -out server.crt -days 825 -sha256 -extfile server.ext

:: 5. Check: must print "server.crt: OK"
openssl verify -CAfile ca.crt server.crt
```

> 💡 In Windows `cmd`, a `\` at the end of a line is **not** a line continuation (that's Linux). Keep each command on one line.

## After generating

1. Print the CA certificate: `type C:\vitalguard\certs\ca.crt`
2. Paste it into **both** `patient_device/ca_cert.h` and `nurse_station/ca_cert.h` (between the `R"EOF(` and `)EOF"` markers).
3. Restart Mosquitto.

If your PC's IP address changes, regenerate `server.crt` (steps 2–5) with the new IP. The CA can stay the same, so the boards need no change.
