# SPDX-License-Identifier: GPL-3.0-or-later
"""Stage a pinned dependency from a local Git object database, ignoring working changes."""
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile

REV = "046b3b381595509d0939fa84b14a90978f46ff63"
BUILD = Path("build")
SDK = BUILD / "aasdk"


def main(repo):
    BUILD.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        stage = Path(tmp)
        tree = sp.check_output(["git", "--no-replace-objects", "-C", repo, "archive", REV])
        sp.run(["tar", "-xf", "-", "-C", stage], input=tree, check=True)
        with open("aasdk.patch", "rb") as patch:
            sp.run(["patch", "--batch", "--fuzz=0", "-p1", "-d", stage], stdin=patch, check=True)

        # The test wrapper supplies its own short-lived credentials. Do not
        # compile the SDK's default certificate or key into the test binaries.
        cryptor = stage / "src/Messenger/Cryptor.cpp"
        source = cryptor.read_text()
        for field in ("cCertificate", "cPrivateKey"):
            prefix = f"const std::string Cryptor::{field} = "
            source, count = re.subn(re.escape(prefix) + r'".*?";', prefix + '"";',
                                    source, flags=re.DOTALL)
            if count != 1:
                raise RuntimeError(f"Unexpected AASDK declaration for {field}")
        if "-----BEGIN" in source:
            raise RuntimeError("Unexpected embedded credential in AASDK")
        cryptor.write_text(source)
        if SDK.exists():
            raise SystemExit("Use a fresh receiver/build directory when changing the SDK patch.")
        stage.rename(SDK)


if __name__ == "__main__":
    if len(sys.argv) != 2 or not sys.argv[1]:
        raise SystemExit("Set AASDK_REPO to the external AASDK checkout. See receiver/README.md.")
    main(sys.argv[1])
