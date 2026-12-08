#!/bin/sh
# The apt and dnf repositories, signed, from the release's packages:
#   packaging/repos.sh PACKAGES SITE
# PACKAGES holds a folder per release: trixie/, noble/ … (.deb) and
# fedora-44/ … (.rpm). SITE becomes the GitHub Pages site. The key is
# gpg's KEY (the signing subkey), in GNUPGHOME.
set -eu
packages=$1 site=$2
: "${KEY:?the signing subkey}"
rm -rf "$site"
mkdir -p "$site/apt" "$site/rpm"

# The public key, as apt (binary) and dnf (armored) take it.
gpg --export "$KEY" > "$site/overfin.gpg"
gpg --armor --export "$KEY" > "$site/overfin.asc"

# apt: a suite per release, named by its codename; the files in pool/.
for dir in "$packages"/*/; do
    suite=$(basename "$dir")
    case $suite in fedora-*) continue ;; esac
    mkdir -p "$site/apt/pool/main/$suite" "$site/apt/dists/$suite/main/binary-amd64"
    cp "$dir"*.deb "$site/apt/pool/main/$suite/"
    (cd "$site/apt" &&
        apt-ftparchive packages "pool/main/$suite" > "dists/$suite/main/binary-amd64/Packages" &&
        gzip -9kn "dists/$suite/main/binary-amd64/Packages" &&
        apt-ftparchive \
            -o APT::FTPArchive::Release::Origin=Overfin \
            -o APT::FTPArchive::Release::Label=Overfin \
            -o "APT::FTPArchive::Release::Suite=$suite" \
            -o "APT::FTPArchive::Release::Codename=$suite" \
            -o APT::FTPArchive::Release::Components=main \
            -o APT::FTPArchive::Release::Architectures=amd64 \
            release "dists/$suite" > "dists/$suite/Release.tmp" &&
        mv "dists/$suite/Release.tmp" "dists/$suite/Release" &&
        gpg --local-user "$KEY!" --clearsign -o "dists/$suite/InRelease" "dists/$suite/Release" &&
        gpg --local-user "$KEY!" --armor --detach-sign -o "dists/$suite/Release.gpg" "dists/$suite/Release")
done

# dnf: a repository per release; the packages and the index both signed.
for dir in "$packages"/fedora-*/; do
    release=$(basename "$dir")
    repo="$site/rpm/$release/x86_64"
    mkdir -p "$repo"
    cp "$dir"*.rpm "$repo/"
    rpmsign --define "__gpg $(command -v gpg)" --define "_gpg_name $KEY!" --addsign "$repo"/*.rpm
    createrepo_c --quiet "$repo"
    gpg --local-user "$KEY!" --armor --detach-sign -o "$repo/repodata/repomd.xml.asc" "$repo/repodata/repomd.xml"
done

cat > "$site/overfin.repo" <<'END'
[overfin]
name=Overfin
baseurl=https://overfin.github.io/desktop/rpm/fedora-$releasever/$basearch
enabled=1
gpgcheck=1
repo_gpgcheck=1
gpgkey=https://overfin.github.io/desktop/overfin.asc
END
touch "$site/.nojekyll"
