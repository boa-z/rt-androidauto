# Android Auto public interoperability identity

`jvc-headunit.crt` and `jvc-headunit.key` are the public JVC Kenwood head-unit
identity published by OpenCarDev in `aasdk`'s `cert/` directory. The source
project describes the certificate as a publicly available default used for
Android Auto communication and explicitly includes both files in that
directory.

Source: <https://github.com/opencardev/aasdk/tree/newdev/cert>

These files are for local interoperability testing only. The identity is
issued by Google Automotive Link, names JVC Kenwood, and is not an identity
owned by this project. Do not use it to represent another manufacturer or
ship it as a production credential. Its public availability does not grant
additional rights beyond the source project's publication; confirm the
applicable terms before redistribution in products.
