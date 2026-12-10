# End-to-end CLI verification for Lab 5 (sigtool)
cmake_minimum_required(VERSION 3.20)
if(NOT TOOL)
  message(FATAL_ERROR "TOOL path is required")
endif()
if(NOT WORK)
  message(FATAL_ERROR "WORK dir is required")
endif()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

function(expect_pass name)
  execute_process(COMMAND "${TOOL}" ${ARGN} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "[${name}] expected exit 0, got ${rc}\nout=${out}\nerr=${err}")
  endif()
endfunction()

function(expect_code name expected_rc)
  execute_process(COMMAND "${TOOL}" ${ARGN} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT rc EQUAL expected_rc)
    message(FATAL_ERROR "[${name}] expected exit ${expected_rc}, got ${rc}\nout=${out}\nerr=${err}")
  endif()
endfunction()

# 1. --help
expect_pass("help" --help)

# 2. ECDSA-P256 PEM roundtrip + tampered message negative test
expect_pass("p256_keygen" keygen --algo ecdsa-p256 --pub "${WORK}/p256.pub.pem" --priv "${WORK}/p256.priv.pem")
expect_pass("p256_sign_raw" sign --algo ecdsa-p256 --priv "${WORK}/p256.priv.pem" --text "NT219 Lab 5 UTF-8: mật mã" --out "${WORK}/p256.sig")
expect_pass("p256_verify_ok" verify --algo ecdsa-p256 --pub "${WORK}/p256.pub.pem" --sig "${WORK}/p256.sig" --text "NT219 Lab 5 UTF-8: mật mã")
expect_code("p256_verify_tampered" 1 verify --algo ecdsa-p256 --pub "${WORK}/p256.pub.pem" --sig "${WORK}/p256.sig" --text "NT219 Lab 5 UTF-8: tampering")

# 3. ECDSA-P384 DER + SHA-384 + Base64
expect_pass("p384_keygen_der" keygen --algo ecdsa-p384 --key-format der --pub "${WORK}/p384.pub.der" --priv "${WORK}/p384.priv.der")
expect_pass("p384_sign_b64" sign --algo ecdsa-p384 --priv "${WORK}/p384.priv.der" --hash sha384 --encode base64 --sig-format der --text "p384" --out "${WORK}/p384.b64")
expect_pass("p384_verify_b64" verify --algo ecdsa-p384 --pub "${WORK}/p384.pub.der" --hash sha384 --encode base64 --sig-format der --sig "${WORK}/p384.b64" --text "p384")

# 4. RSA-PSS-3072 roundtrip + policy negative tests
expect_pass("rsa_keygen" keygen --algo rsa-pss-3072 --pub "${WORK}/rsa.pub.pem" --priv "${WORK}/rsa.priv.pem")
expect_pass("rsa_sign" sign --algo rsa-pss-3072 --priv "${WORK}/rsa.priv.pem" --text "rsa message" --out "${WORK}/rsa.sig")
expect_pass("rsa_verify" verify --algo rsa-pss-3072 --pub "${WORK}/rsa.pub.pem" --sig "${WORK}/rsa.sig" --text "rsa message")
expect_code("hash_policy_p256_sha384" 8 sign --algo ecdsa-p256 --priv "${WORK}/p256.priv.pem" --hash sha384 --text "x" --out "${WORK}/bad.sig")
expect_code("algo_mismatch" 5 verify --algo ecdsa-p384 --pub "${WORK}/p256.pub.pem" --sig "${WORK}/p256.sig" --text "x")

# 5. Batch verify (2 messages)
file(WRITE "${WORK}/b1.bin" "batch one")
file(WRITE "${WORK}/b2.bin" "batch two")
expect_pass("batch_sign1" sign --algo ecdsa-p256 --priv "${WORK}/p256.priv.pem" --in "${WORK}/b1.bin" --out "${WORK}/b1.bin.sig")
expect_pass("batch_sign2" sign --algo ecdsa-p256 --priv "${WORK}/p256.priv.pem" --in "${WORK}/b2.bin" --out "${WORK}/b2.bin.sig")
file(WRITE "${WORK}/manifest.tsv" "b1.bin\tb1.bin.sig\nb2.bin\tb2.bin.sig\n")
expect_pass("batch_verify_ok" batch-verify --algo ecdsa-p256 --pub "${WORK}/p256.pub.pem" --manifest "${WORK}/manifest.tsv" --threads 2)

# 6. Bonus formula-demo
expect_pass("formula_demo" formula-demo)
