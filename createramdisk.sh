source="/home/pallaire/devs/3rdparties/1brc/measurements.txt"
dest="/mnt/ramdrive/1brc.txt"

if [ ! -f $source ]; then
	echo "Data source do NO exists."
	exit 1
fi

if ! mountpoint -q /mnt/ramdrive/; then
	mount -t tmpfs -o size=15G tmpfs /mnt/ramdrive
	#mount -t ramfs -o nosuid,nodev,noexec,mode=1777 ramfs /mnt/ramdrive

	if ! mountpoint -q /mnt/ramdrive/; then
		echo "Drive is NOT mounted."
		exit 1
	fi
fi

if [ ! -f $dest ]; then
	echo "Copying $source to $dest ... this can take a while"
	cp $source $dest
fi
