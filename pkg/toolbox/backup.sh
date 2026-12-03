# backup.sh: copy the files in this folder to the backup folder
# (settings > Package: toolbox, or: setting toolbox dest /mybackup)
dest=$(setting toolbox dest)
if not exists $dest
  mkdir $dest
end
n=0
for f in *.*
  if isfile $f
    cp $f $dest/$f
    let n = $n + 1
  end
end
echo backed up $n files to $dest
