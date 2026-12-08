# Skill client test identities

`tests/faristol_skill_client_test.py` uses these files. They let the test run
with Python alone, with no `openssl` executable.

| File | Use |
| --- | --- |
| `server-cert.pem`, `server-key.pem` | The identity of the loopback test server. The client trusts `server-cert.pem`. |
| `other-cert.pem`, `other-key.pem` | A second identity. The client trusts `other-cert.pem` and must reject the server. |

The private keys are public. They are for these tests only. Never trust these
certificates or use these keys anywhere else.

Each certificate has the shape of the certificate that Faristol issues
(`src/FaristolTlsIdentity.cpp`): a self-signed EC P-256 leaf with `CA:FALSE`,
`digitalSignature` key usage, `serverAuth` extended key usage and IP subject
alternative names. It is valid for 100 years.

OpenSSL 3.0.13 generated the files with this command, run in this directory.
`-config /dev/null` stops the OpenSSL default configuration from adding
`CA:TRUE` or other extensions.

```sh
for name in server other; do
openssl req -x509 -config /dev/null -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes \
  -keyout "$name-key.pem" -out "$name-cert.pem" -days 36500 -subj "/CN=faristol-test-$name" \
  -addext "basicConstraints=critical,CA:FALSE" -addext "keyUsage=critical,digitalSignature" \
  -addext "extendedKeyUsage=serverAuth" -addext "subjectAltName=IP:127.0.0.1,IP:::1"
done
```
