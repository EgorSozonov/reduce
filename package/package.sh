#! /usr/bin/bash
app=$1
packDir=$(realpath $2)
vers=$3

if [[ -z "$app" || -z "$packDir" ]]; then
	echo "Must set application name and packaging dir! Examples:"
	echo "package/package.sh package dir"
	echo "package/package.sh package dir version"
	exit 1
fi
if [[ -z "$vers" ]]; then
	vers=$(git describe --tags --abbrev=0 trunk)
fi

#0. Generate destination dir
original="$(pwd)"
dest="$packDir/$app-$vers"
/usr/bin/rm -rf "$dest"
/usr/bin/mkdir -p "$dest"

#1. Generate the source tarball at that specific version
theTarball=$dest/tarball.tar
git -c core.abbrev=no -C "$pwd" archive --format tar "$vers" > $theTarball
checksum=$(sha256sum $theTarball | cut -d ' ' -f 1)

#2. We use a PKGBUILD with the local source to build the package, and generate a PKGBUILD
#with the original source to have something to upload to AUR etc.
sed -z -e "s|sha256sums=\([^)]*\)|sha256sums=('$checksum'|" \
	-e "s|source=\([^)]*\)|source=(tarball.tar|" \
	-e "s|pkgver=_|pkgver=$vers|" \
	package/PKGBUILD > $dest/PKGBUILD

cp package/changelog.txt $dest/changelog.txt

#3. Actually build the package
(cd $dest \
	&& makepkg -c \
	&& /usr/bin/rm tarball.tar \
	&& sed -z -e "s|pkgver=_|pkgver=$vers|" \
		-e "s|sha256sums=\([^)]*\)|sha256sums=('$checksum'|" \
		"$original/package/PKGBUILD" > "$dest/PKGBUILD" \
	&& echo "Package built: $app version $vers. Location: $dest" \
	|| echo "ERROR when building package")

