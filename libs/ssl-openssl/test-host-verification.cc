//==========================================================================
// ObTools::SSL_OpenSSL: test-host-verification.cc
//
// Tests for checking a server certificate's host name (subjectAltName or
// CN, with wildcards, or an IP address) against the host connected to
//
// Certificates (valid for 100 years) were made with openssl: a test CA
// and three server certificates it signed - for localhost (with
// IP:127.0.0.1), wrong.example.com and *.example.test
//
// Copyright (c) 2026 Paul Clark.  All rights reserved
// This code comes with NO WARRANTY and is subject to licence agreement
//==========================================================================

#include <gtest/gtest.h>
#include "ot-ssl-openssl.h"
#include "ot-file.h"
#include <sys/socket.h>
#include <unistd.h>
#include <thread>
#include <csignal>

namespace {

using namespace std;
using namespace ObTools;

const auto ca_cert = string{R"(-----BEGIN CERTIFICATE-----
MIIDFzCCAf+gAwIBAgIUKOtkr3dd6r3K65OpZTbskgq3iQgwDQYJKoZIhvcNAQEL
BQAwGjEYMBYGA1UEAwwPT2JUb29scyBUZXN0IENBMCAXDTI2MTIwMTE3NDEwOFoY
DzIxMjYxMTA3MTc0MTA4WjAaMRgwFgYDVQQDDA9PYlRvb2xzIFRlc3QgQ0EwggEi
MA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQC7wY6ijAief0fsVxCqfq4YLjuR
xAH4FST9ONA5xuyofll1KaRDZ+t+zMsHIOVbTQhuzvMo9Z7NH2OorpCSWmLzdHE7
fRBBQJOItFdfC8aQ3gi0fW99BpYK89+uQKhvSRntmwwg5MWzwvH4K0z05EvWKPh7
VXBVKQuuXDeiJ8z7cIJre/lg3LLP46zxObklq51PY3VYtzT8JW0Hn9A5p7RDV+0P
zLi/0+BSuEIvmdq66Nvrg4k/C1mQ4qZcRNgQ/o1MBPGG6YjHaeghpzdM9ZUMwkoQ
oI4D2+aSMENVMiyeNnaew+CbxvK4YepHjaFzeOtOyUPWOGd/qZ5DTU+wOb0tAgMB
AAGjUzBRMB0GA1UdDgQWBBSm+H5Jj2/Aa29z8z2vvbdBavEHfTAfBgNVHSMEGDAW
gBSm+H5Jj2/Aa29z8z2vvbdBavEHfTAPBgNVHRMBAf8EBTADAQH/MA0GCSqGSIb3
DQEBCwUAA4IBAQBF0QqSTIRYGerspIWUW6hXOlsK7auooLRh+NYTXsf2xDihHUwF
jD7QFHEJMKSLSQp9IEDAKVXA6UQ3/jSHhGtOKdp4yvfjV9t9cqAsUBp/X2zpw7vn
Jzqftd0WCZDDYwVNvvySK3gk437pXEMb7L39RTh8XMwNW9U5rzpA56wyi9HKpmDt
62Blg9RYXLZtgpamdJz8wuxLG/MkOL1KKuimJVzQlmv7ue/CnBPL50SaOVkSd6aX
5+a6gdqdwcPqrHWUDYnXqDnM+yftrLnAPT7JDDrn+auYLtTKmp9gEe994vbLsjWK
x2HvTm5MeYyhHC06AL/UrTg2aUnVOnes8cW5
-----END CERTIFICATE-----
)"};

const auto localhost_cert = string{R"(-----BEGIN CERTIFICATE-----
MIIDSzCCAjOgAwIBAgIUVLDPfodz71ypHlk1/xS+aMNp+Q0wDQYJKoZIhvcNAQEL
BQAwGjEYMBYGA1UEAwwPT2JUb29scyBUZXN0IENBMCAXDTI2MTIwMTE3NDEwOVoY
DzIxMjYxMTA3MTc0MTA5WjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwggEiMA0GCSqG
SIb3DQEBAQUAA4IBDwAwggEKAoIBAQDJcll6cCXkd3GZHuK0XlWyZFacckOvcG6a
y9afpiq1a2Ktlm+/DCwYBn5WjGNIAVjAa4d/v2P1Qsy+NHSn/AENRUA1UhvzyRTK
a5/MmtDTNOIsBlUlyehVZUx3YKGPFALUoOfR7yhN7u3XeseZrF7HNTBoC6Qjt8jM
wRkBQXo+nUECnxFPxoEdwdWOdyueMlpsThyzMF9sD+i/xtSzDvFDMApLKFbNFNgd
yws8uQ5xj52KMyZ9jls9G+ANyMpLntBTw0TOTLD1RnT8XMXbWIF31+NplH0nBpgn
s0+dmOZMj2zlMFnR+aAsAnOOf8FOExGmhBvT9lW7raInT22DU+qhAgMBAAGjgYww
gYkwGgYDVR0RBBMwEYIJbG9jYWxob3N0hwR/AAABMAkGA1UdEwQCMAAwCwYDVR0P
BAQDAgWgMBMGA1UdJQQMMAoGCCsGAQUFBwMBMB0GA1UdDgQWBBRwr/J8zbhPQr2/
Ntwr+b78w4qzXjAfBgNVHSMEGDAWgBSm+H5Jj2/Aa29z8z2vvbdBavEHfTANBgkq
hkiG9w0BAQsFAAOCAQEAG5crzVrTFbUlNVQbOqarlQXmz0CzeTbpzF039vqD5hVH
RJx8w+wTKVUSu0IWtMMMqyXyS18Rz7oZ3/g/LXbDyM/Fn5K8qakFG1fk2ENW5XRw
yEEiDoJ/FI/AT0yxIWlB4ByMXbntwbC/YDdqieBidzF6ZbSVBnLJmLBmTaI0v/kM
l0YgQvURabU22pCp3Sb9Q9IiMmQszg+po0C4XqONdK6umdaImtQSzlcYaYFtHBR/
zEUw8g4NRQkfvJ94rpR1vf+2XlwJoE8h20A3rH3pB+Z6fveD0HNWRR2B+sfCq/Ji
DqMNT6AiCy5EuYMNzB3iNeMqYUOySXHLq07Jv2YIrA==
-----END CERTIFICATE-----
)"};

const auto localhost_key = string{R"(-----BEGIN RSA PRIVATE KEY-----
MIIEpAIBAAKCAQEAyXJZenAl5HdxmR7itF5VsmRWnHJDr3BumsvWn6YqtWtirZZv
vwwsGAZ+VoxjSAFYwGuHf79j9ULMvjR0p/wBDUVANVIb88kUymufzJrQ0zTiLAZV
JcnoVWVMd2ChjxQC1KDn0e8oTe7t13rHmaxexzUwaAukI7fIzMEZAUF6Pp1BAp8R
T8aBHcHVjncrnjJabE4cszBfbA/ov8bUsw7xQzAKSyhWzRTYHcsLPLkOcY+dijMm
fY5bPRvgDcjKS57QU8NEzkyw9UZ0/FzF21iBd9fjaZR9JwaYJ7NPnZjmTI9s5TBZ
0fmgLAJzjn/BThMRpoQb0/ZVu62iJ09tg1PqoQIDAQABAoIBAAbdYrc4GH0kpOEM
RbrSdtEmzNzKoraDz6vEGS2aQrJT/9TdNN7/JzGFEcvD6k413Ym7ywOgyLiUQi3p
KQs1x0Nl12j5wgIYxCCcckxNVPhy65Ix1Qz98xuV4Xk1TcwhE8ed2XM0rIbwsXeP
s5BFE3sZEOvlbv6DRiXUHr9a394/piX0hzrnXbM1fn3e2YVG0Ii+4PMm77RrlEmj
4Y0cTauOvY0+CpEf7wR1hlTnvBoZkZFeZJihwnBZa74UIqBkJD3/aieTF3Z7DX9e
qNViDrk8wg3CA7PWihL4WixnIWCn4yPb0RGrMj3cTRWBTWtVs7uFkwH0ndlpiOYm
+gBTVMECgYEA5xxLUmVrDTUjCKh/pDpPdlKKereyT+U7wAfa0kr63DYjEHehzjS7
ETQzAOpnD7+RsGzu3FdUrEtFugAyW+6WGasVT+kvQplJBNLpl8my/TIN80mu1LGB
7lE8mTtmxnqphLQxAFv0pMFcVf6KbQHCR7e1Uept64BkahagxSvrzc0CgYEA3yQ5
eZfVf9ci9hV/eD61ca1RbEHPWPYs4CJt3BV8wv579drBZbD57sHygUFFf+/aDEMF
jfelYuV5D6TBmlHdioy/+UpNYQkEeJiLJuF6QH6M4oocNLPshoMyHGQvoK9dcrCV
BbCGcb5DqEh2mU6OVfFotcqz/txyESC+iO/v3CUCgYAPyaoHlfALNe8Pv1sA4A7f
mWHmYjgnJxS+2IqFRSP/+R7KGDIQgR+qXDODw3+I3uBX+gkTOlAJeRbpTuwhxZmx
ZTOOgvJ8jTYkwze768Zzb4DudsEfvISQwDHwkdNCicycySZzzNRYkPD62umf6rfX
6F/VmbsqlFnHuYYAEjEInQKBgQC68CYWb9U1HI71il0X57EqYwDrqNaEuPgvbaiL
0JSM55YCChorj3BTTbhUANKws8gArcVhgi7UA1rAeE6Zciwffnr15gGdYWiVf3ZU
RGGe1mZBA2NN484rgo3gqy4bd87Z3oV6FsELWVJlERAKr30fEveeFQtmYFhPcRcu
sZRI4QKBgQDXWvWYdry823FQSU0BhtEv6vdqBbrGnAKDJLurM4YfKN3VXqcRziG3
ylQrCUwuu89VTWHDQjReEAyLXpsxUUuqp2EgF3uIglLyyCNyWQyfoUh2JfaAJiye
Yd252vqx1LQGtIJYxmUj0eVqsWu6tql/57yb1yZ6qw2RBoCACgu9+g==
-----END RSA PRIVATE KEY-----
)"};

const auto wrong_cert = string{R"(-----BEGIN CERTIFICATE-----
MIIDVTCCAj2gAwIBAgIUVLDPfodz71ypHlk1/xS+aMNp+Q4wDQYJKoZIhvcNAQEL
BQAwGjEYMBYGA1UEAwwPT2JUb29scyBUZXN0IENBMCAXDTI2MTIwMTE3NDEwOVoY
DzIxMjYxMTA3MTc0MTA5WjAcMRowGAYDVQQDDBF3cm9uZy5leGFtcGxlLmNvbTCC
ASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBAJpc3H9RogYw10+HnAaIigTF
KRqqfNbqfdGEwaAhciBOL09MiCR5gWo+MIkNRYBJkhPYsHylmdXoKHAZ8AcLNQfP
p8xilgjRrjbfcX+E4FYDYvzdXlRQE3P7mmYbpiMWRo/pJujS81cj3TD0FRlwNI23
TR6dO0ugdySNBDcZhxZ0PtQReLbTnwagcZ8Q4bMWJtbwkIlFvgVNFOaYMWC2Uon0
LVZX3hgiLeZbf3KNKNu0R1/na0T4Zw9ctGcDIVNpIzol7W7fKkADdnQOjoZu0ALh
JXkY1RxdfnHSOyuO2ljmPjntn4fD6MRY+JH5W8EDixRDPaCllYwxbfiufLVYMpkC
AwEAAaOBjjCBizAcBgNVHREEFTATghF3cm9uZy5leGFtcGxlLmNvbTAJBgNVHRME
AjAAMAsGA1UdDwQEAwIFoDATBgNVHSUEDDAKBggrBgEFBQcDATAdBgNVHQ4EFgQU
Gy1Wk/wngCPbhTB5ToVKKmAKYj8wHwYDVR0jBBgwFoAUpvh+SY9vwGtvc/M9r723
QWrxB30wDQYJKoZIhvcNAQELBQADggEBAImdRd/wtFeEG6afsr6AIrLmdc2hrGiA
+J2p5d4sLvmkvwYcCm4mWnVvpZd1FgDsslpiEtuU8h+tv0dfCmqHaWbW3TFYxaQj
nn89LZDY3Z0awHUCVmHYS5aPSWPCAGiiLuwXdvRDUV0ab8nJdHZ1yfm/2eiQy/18
/c94d4A15iYH/6owc8ONsrb2n9Lxgo7gcJ5N403dz7h8Qx4mRI4VDYQg160TbLkz
ioDkzDB5a9FBA2bihOvMDotRPev0bAQwF1jm3eP7a0uRehS/y9pBrJThiK2WVJkA
pQsmx6lbhhnNRniyXaqv4Fh+PbCF+0h9Zmk3x2qbMfPQ92eprLLuPNI=
-----END CERTIFICATE-----
)"};

const auto wrong_key = string{R"(-----BEGIN RSA PRIVATE KEY-----
MIIEpAIBAAKCAQEAmlzcf1GiBjDXT4ecBoiKBMUpGqp81up90YTBoCFyIE4vT0yI
JHmBaj4wiQ1FgEmSE9iwfKWZ1egocBnwBws1B8+nzGKWCNGuNt9xf4TgVgNi/N1e
VFATc/uaZhumIxZGj+km6NLzVyPdMPQVGXA0jbdNHp07S6B3JI0ENxmHFnQ+1BF4
ttOfBqBxnxDhsxYm1vCQiUW+BU0U5pgxYLZSifQtVlfeGCIt5lt/co0o27RHX+dr
RPhnD1y0ZwMhU2kjOiXtbt8qQAN2dA6Ohm7QAuEleRjVHF1+cdI7K47aWOY+Oe2f
h8PoxFj4kflbwQOLFEM9oKWVjDFt+K58tVgymQIDAQABAoIBACm3gfG4rpiMt4ur
Qwvy95XtcLvfqmhsq/8lKSztDQpVBu0f6kUtPz/mubg4SXmvqFZLv/qXyJjqKo+N
OvS0XysSwC74z8JnZHU48tP7JaOpO6XJ77XKhE9ahnIk88PUv9IhuR2/8PqyWxNh
S5h53gIUsTdeV8mK/tf2clavw/XZncSGE+F+ulLFB+u9G+YqgBc0krId3S42csIr
vtqJ6eihZyMiDXdjcgvrn0uhejUOJoIrdg9m5u7hoKvtnzWgLCHUbaMi29jfOQO+
iFTWeNWghCiwpixCQFzG1ocJUgpmyA+eWcXUVqrCROXZ6QNox6CXgYA7fgHZdPpS
wqgmDo8CgYEA2ZBFmeHxTWTXsBPFfAs9giWzctTRMszPTWLZ/1L1OH10CLFPRz9Y
E2X0kAamiCGy++EnnlSxTVh9HxYtDF+PVRuNXv1AVGRFzhvo/vo5AwDam47+ezgZ
xlx2gXOaK7h/nb0oz/ekElr88ojVQ4QMnm8gDvNvbLCi+I4bHfnJdPMCgYEAtaI2
HXdowdDa+sjrETKXL2kY1pTx5ekUbsBn5fMtTebJLpaific5iWTK8EVGsqutFBME
gtBVz0XSSPDM5tHDVTZ1Wr3JBsnlgjN0cRSt6tbcdZbdo7sM5MvOivC9db9QJtK/
vwv8PrHniZYEwN30daBbxnI5sKssMG5b8I8ozUMCgYEAtNB9t/Wa+Up9I55a+8vP
s9GngSE0ODcVduhX6yZEHU3OWMcb70fK6FxM1EJitzLisQmgRqt2q6SGYIaqq+Tj
l8UNSkvJ4hlwFmsFypulNETKaox+HWQzr7L63n14PSvaC/vA5o6W8pZiMSPdsn4V
irsqdqKFEV0AJPjdupz1fFcCgYACzUzOaZApJUKribvumPwyFAn5DXUp2c2h47/2
kSjKwduqp1I8ZfiCQRbMXBU6HmHeJGj2Z6ZbOzWCQIy4ptW/k8Z9rt3SB/1NY+PQ
9sO0Erp16ezjYLhTMz2tcQdLMLdY0fl5RgMPKIls2u6Z1xK1WdLwncR8EDfvS1SJ
wnubpwKBgQClteiQ38dzNwEAjwtzOp9Ff3IWv2XMzQGjG+F6P0Xv6j5jfLHPDpd3
S8XlHIuDwvEyq1nZJzDvZ4jTTxY0+Ko5f0Zx17TAC9SQ/KtJkun7h2y0LD62JVWL
nrk1pkOS4ZPdc3mTpI3nBOX+uxvy8sB9P0dainJFb9YptKKbRY90ZA==
-----END RSA PRIVATE KEY-----
)"};

const auto wildcard_cert = string{R"(-----BEGIN CERTIFICATE-----
MIIDTzCCAjegAwIBAgIUVLDPfodz71ypHlk1/xS+aMNp+Q8wDQYJKoZIhvcNAQEL
BQAwGjEYMBYGA1UEAwwPT2JUb29scyBUZXN0IENBMCAXDTI2MTIwMTE3NDEwOVoY
DzIxMjYxMTA3MTc0MTA5WjAZMRcwFQYDVQQDDA4qLmV4YW1wbGUudGVzdDCCASIw
DQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBAN4dI1bDC41kg0J9o9svPND3nykR
rS6ENOje1aSzkQqT1WlDkDN1VVTKdG5bmhJ3zQ2a3h6yDQzP54CvtZzswhrh+Slq
hCA1a/Kteb16DQkIE0/seC8AyYL7KIGZ0VuGgTKpG+WmYZ48TBkm4iVJ/HM1zRpE
aD+D8ovibOINHdiinuDEca4GWTRn5BA0cQHZX0bCJHJ+qe3BNp79eeojnljwdqV4
hOImDw5ZpA7N/7hMLf8mtsqp9v4jcT8lmQKEXPRRgl5/QQrikyYDa8QzZtIMvwn+
ngyvftmZRcIVLlxIijo1cyqkUZgSiZYVtalC/bpe4HT26cc2cWSjHeg2SRECAwEA
AaOBizCBiDAZBgNVHREEEjAQgg4qLmV4YW1wbGUudGVzdDAJBgNVHRMEAjAAMAsG
A1UdDwQEAwIFoDATBgNVHSUEDDAKBggrBgEFBQcDATAdBgNVHQ4EFgQUFjwMve6D
MoJKG47fuIrZIemEXwgwHwYDVR0jBBgwFoAUpvh+SY9vwGtvc/M9r723QWrxB30w
DQYJKoZIhvcNAQELBQADggEBAJctfa95GPJZqu2J8CyQpWlhpTpABS+17y//rL6K
On7ifzTLWrn6bFWNmAd8OZauR9mxriAtyfR7Zxao/mXsMFsZ7j0Xqbenbj44QTDv
ycrnyH0cTjvZEQNRt3UNtw/4llsUmxMB80qpzemV1ykMN/yQhPo7RiVn3NI7x0D4
qT2Lh7jJeONsyxPHMsbP55wmGS9Do6FNwYGln3URT4vFbysDB951zH9zLlNykAjS
qT4DR4DHFSkDFQtAZcQJqASPnlhno7LqR0Ps6Qt2wwHD0zBKmGCATM2I6OLv8W3e
S/OCOChAzTg0THmtnZaUPZe5tS5GU6+Zo4d9TqP16RSxOyE=
-----END CERTIFICATE-----
)"};

const auto wildcard_key = string{R"(-----BEGIN RSA PRIVATE KEY-----
MIIEpAIBAAKCAQEA3h0jVsMLjWSDQn2j2y880PefKRGtLoQ06N7VpLORCpPVaUOQ
M3VVVMp0bluaEnfNDZreHrINDM/ngK+1nOzCGuH5KWqEIDVr8q15vXoNCQgTT+x4
LwDJgvsogZnRW4aBMqkb5aZhnjxMGSbiJUn8czXNGkRoP4Pyi+Js4g0d2KKe4MRx
rgZZNGfkEDRxAdlfRsIkcn6p7cE2nv156iOeWPB2pXiE4iYPDlmkDs3/uEwt/ya2
yqn2/iNxPyWZAoRc9FGCXn9BCuKTJgNrxDNm0gy/Cf6eDK9+2ZlFwhUuXEiKOjVz
KqRRmBKJlhW1qUL9ul7gdPbpxzZxZKMd6DZJEQIDAQABAoIBABSrhU9Jlzvt+sS6
y+XJBEtcGyM0YmrESE1tkCTW+YX2+P+ZSoRt0TMy8T/kS9CXkCBJsicM7pr4VBtA
ZTg4oXdLLtrniNE1URm3gojoBunsWiojbJHPOT5a7WUvywrN8YMLhGDMQyRf7yME
ejvHIiexZFtv7a9CsiH9DQePLSDGR3Zv+y7tVqbHBd4t3qq2ZoGW9hWjWXposAhs
59+q5dCOVTSTjbTJsqN0XcambVvaEzTszfTjxlq/BwSyfXCz82CmEtUH8vz+AMDy
+DxRPNzp9Y7jSA7Gt8c0FOS+HFrnBl33cP0ftsrG2oqxB9TeFE4hBXdS07PKLaKP
KlfRlkMCgYEA9srFafrHJZW6Hfwr15favj6A7z5TS1bgfUkYxN3A/6JlL3H7Juml
6CSgRjWPODnuDFS+6yeTZW7QendFRqwnMuTil4PZE+vAhBtMytxImJXzR3o3YFzX
zZPSvFyvY3A00VQZNmtuOqjT57KD/tGS3IgdZinF2KWiv/QJmXyvVT8CgYEA5man
Mm0MHoXMFxkPgrXrhXWc7H6+nLWnuYLicMxqt7gpi7DlMlYP7Velvw2ZqaaCzn4b
5tDjxNO0uYjJrcnB1mIybrrzV4XWWeKIvgqKBEvONizwSDDVAx9bko7jt5Rja8qj
MCbYzvCV/3czKkGoNuFQjzhwCD6QxlvGpgE1Pa8CgYBJmbWAYsrrmZi1ApSsqlwR
KqDXONYsfM9cbeVWKPA7DNpyaOLG+x2AexPVfHmnAhfNU6TQiq/5qy+/pjxh1Euo
cPxmxWqC92clvuKLCWEZKHcyVO+Y7Hdrlu9dP6MK29bUqukOAsIP+nOgAOw+nY/X
9zwVUNXxQ4yjBIusW7QKjwKBgQDD21mgPSDDRZvTusL7q2f2AKAQTkH891MIGSIj
HzJM0OnITOzZGF3btdk5CveoRtsFbCCN2t70b78+xPAkotD7TGhwxs2bhjNMH418
d3sR4dr/JL5xr8k0KVDvyjX71dGaTRziDvPZHp10GEFPV5cGaAzSYvihmYX6iQPa
FEbNEwKBgQCMUL+RK4u6pFeYs8YjD/ihZ2LUkemfhB1IUqDscohWju6YkoDaShJV
+d2V+c1sUzlzoDRtNSj61DDJxh0mU03Mv8Xu0z95qnDeHlA/Bx5okQfC04jQkNh4
gWT/HlAldpd5my7JZjYTiK64xBDI+fE9bZOK66Eq0NACL6rXgjmCTg==
-----END RSA PRIVATE KEY-----
)"};

//--------------------------------------------------------------------------
// Do a TLS handshake over a socketpair: a server with the given
// certificate and key, and a client trusting only the test CA, connecting
// to 'host' (as SNI), checking the host name if 'check_host'.  If not
// 'trust_ca', the client trusts nothing.  Returns whether the client
// connected
bool handshake(const string& cert, const string& key, const string& host,
               bool check_host, bool trust_ca = true)
{
  // CA file for the client to trust
  char ca_file[] = "/tmp/test-host-verification-ca-XXXXXX";
  const auto ca_fd = mkstemp(ca_file);
  EXPECT_GE(ca_fd, 0);
  EXPECT_EQ(ssize_t(ca_cert.size()),
            write(ca_fd, ca_cert.data(), ca_cert.size()));
  close(ca_fd);

  int fds[2];
  EXPECT_EQ(0, socketpair(AF_UNIX, SOCK_STREAM, 0, fds));

  SSL_OpenSSL::Context server_ctx;
  EXPECT_TRUE(server_ctx.use_certificate(cert));
  EXPECT_TRUE(server_ctx.use_private_key(key));

  SSL_OpenSSL::Context client_ctx;
  if (trust_ca)
    client_ctx.set_verify_paths(ca_file);
  client_ctx.enable_peer_verification(true);
  if (check_host)
    client_ctx.enable_host_verification();
  client_ctx.set_sni_hostname(host);

  thread server([&server_ctx, &fds]()
  {
    unique_ptr<ObTools::SSL::Connection> c(server_ctx.accept_connection(fds[0]));
  });
  unique_ptr<ObTools::SSL::Connection> client(client_ctx.connect_connection(fds[1]));
  const auto connected = client != nullptr;
  client.reset();
  shutdown(fds[1], SHUT_RDWR);  // Let the server's accept finish
  server.join();
  close(fds[0]);
  close(fds[1]);
  unlink(ca_file);
  return connected;
}

TEST(SSLHostVerificationTest, TestMatchingHostAccepted)
{
  EXPECT_TRUE(handshake(localhost_cert, localhost_key, "localhost", true));
}

TEST(SSLHostVerificationTest, TestMismatchedHostRejected)
{
  EXPECT_FALSE(handshake(wrong_cert, wrong_key, "localhost", true));
}

// Without host checking, as before, only the chain matters
TEST(SSLHostVerificationTest, TestMismatchedHostAcceptedWithoutHostCheck)
{
  EXPECT_TRUE(handshake(wrong_cert, wrong_key, "localhost", false));
}

TEST(SSLHostVerificationTest, TestWildcardMatchesOneLabel)
{
  EXPECT_TRUE(handshake(wildcard_cert, wildcard_key, "www.example.test",
                        true));
}

TEST(SSLHostVerificationTest, TestWildcardDoesntMatchTwoLabels)
{
  EXPECT_FALSE(handshake(wildcard_cert, wildcard_key, "a.b.example.test",
                         true));
}

TEST(SSLHostVerificationTest, TestIPAddressMatchesIPSAN)
{
  EXPECT_TRUE(handshake(localhost_cert, localhost_key, "127.0.0.1", true));
}

TEST(SSLHostVerificationTest, TestIPAddressNotMatchingRejected)
{
  EXPECT_FALSE(handshake(localhost_cert, localhost_key, "127.0.0.2", true));
}

// A chain the client doesn't trust is rejected, even with the right host
// (so verification is really on)
TEST(SSLHostVerificationTest, TestUntrustedChainRejected)
{
  EXPECT_FALSE(handshake(localhost_cert, localhost_key, "localhost", true,
                         false));
}

} // anonymous namespace

int main(int argc, char **argv)
{
  // As ObTools programs do: a peer closing mid-write (the server sending
  // TLS 1.3 session tickets after the client has gone) mustn't kill us
  signal(SIGPIPE, SIG_IGN);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
