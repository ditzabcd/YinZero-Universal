# YinZero X6886 Extreme

Varian shell-only khusus Infinix X6886, XOS 15 / Android 15 (API 35), arm64.
Tidak membawa C, ELF, library, daemon, atau loop pemantauan. ID modul
`yinzero_x6886`; Universal tetap varian terpisah dan tidak boleh aktif bersamaan.

## Perilaku

Tidak ada `service.sh`, `post-fs-data.sh`, daemon, watcher, atau pass otomatis
saat boot. Overlay stub dipasang oleh metamodule tanpa proses YinZero resident.
Stub `logcat` hanya menjalankan shell singkat yang langsung keluar dengan sukses
ketika dipanggil; pemasangan overlay disiapkan installer dan aktif setelah reboot.
Pemeriksaan status dan penghentian service hanya dijalankan saat tombol Action
ditekan. Installer hanya memeriksa deklarasi init untuk menyusun inventaris.
Action menjalankan satu pass sinkron lalu shell-nya keluar:

- menerapkan empat properti vendor yang memiliki trigger di init firmware:
  `persist.vendor.em.dy.debug=1`, `vendor.MB.prdebug=0`,
  `vendor.MB.ftrace.log=off`, dan `persist.vendor.uartconsole.enable=0`;
- meminta init menghentikan service yang tercatat di inventaris firmware, termasuk
  `logd`, logger modem/konektivitas, `mobile_log_d` dan helper-nya, `netdiag`,
  logger HIDL, `tranlog`, serta handler AEE yang deklarasi servicenya terverifikasi.

Inventaris hanya menerima pasangan nama-service dan perintah yang tercatat di
dump publik X6886. Baris `critical` atau `reboot_on_failure` dikecualikan.
Penghentian diminta melalui Android init; Action lalu memindai `/proc` sekali
untuk memberi sinyal hanya ke executable dengan path yang sama persis, lalu
melakukan satu pemeriksaan akhir. Tidak ada pencocokan substring, loop tunggu,
atau proses YinZero yang menetap. Jika executable atau service masih terlihat
aktif, Action melaporkan kegagalan; SELinux atau ROM dapat menolak penghentian.
Init/driver juga mungkin memulai service lagi kemudian; tekan Action lagi bila perlu.

## Daftar firmware yang dipakai

| Service / kelompok | Deklarasi firmware |
|---|---|
| `logd` | [`logd.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system/system/etc/init/logd.rc) |
| `connsyslogger` | [`consyslogger.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/consyslogger.rc) |
| `emdlogger`, `mdlogger` | [`emdlogger.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/emdlogger.rc), [`mdlogger.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/mdlogger.rc) |
| `emdlogger1` | [`meta_init.system.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/hw/meta_init.system.rc) |
| `mobile_log_d` and its five helper services | [`mobile_log_d.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/mobile_log_d.rc) |
| `netdiag` | [`netdiag.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/netdiag.rc) |
| `loghidlsysservice` | [`loghidlsysservice.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/loghidlsysservice.rc) |
| `loghidlvendorservice` | [`loghidlvendorservice.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/vendor/etc/init/loghidlvendorservice.rc) |
| `tranlog`, `vendor.tranlogconfig` | [`init.tranlog.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/vendor/etc/init/init.tranlog.rc), [`init.tranlogconfig.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/vendor/etc/init/init.tranlogconfig.rc) |
| AEE service dan helper yang terdeklarasi | [`aee_aed.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/aee_aed.rc), [`aee_aed64.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/aee_aed64.rc), [`aee_aed64_v2.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/aee_aed64_v2.rc), [`init.aee.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/vendor/etc/init/hw/init.aee.rc), dan deklarasi HAL [`vendor.mediatek.hardware.aee@1.1-service.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/vendor/etc/init/vendor.mediatek.hardware.aee%401.1-service.rc) |

Trigger properti MTK berasal dari [`mtklog.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/vendor/etc/init/mtklog.rc), [`mobile_log_d.rc`](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/system_ext/etc/init/mobile_log_d.rc), serta file logger di atas.

Dump yang dirujuk adalah build publik
`X6886-15.1.1.103SP09(OP001PF001AZ)`, XOS 15.1.1, Android 15 / API 35.
Sumber: [repository firmware X6886](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886)
([README/build metadata](https://gitgud.io/rama-firmware-dumps/infinix/Infinix-X6886/-/blob/X6886-15.1.1.103SP09%28OP001PF001AZ%29/README.md)).
Build yang terpasang di HP belum dibandingkan langsung dengan dump itu.

## Batas dan pemulihan

Mode ini mengurangi log Android, log modem/konektivitas, tracing MTK, dan laporan
crash AEE. Bugreport dapat tidak lengkap. Properti vendor disimpan sebelum
diterapkan dan dipulihkan saat uninstall jika nilainya masih sama dengan nilai
modul. Reboot setelah menghapus modul agar init memulai ulang service dan
kernel mengembalikan kontrol boot-nya. File diagnostik yang sudah ada tidak
disentuh. Audit, SELinux, thermal, daya, dan data log lama tidak diubah.

Installer menolak perangkat yang tidak menyatakan X6886, Android API 35, dan
XOS 15, serta membutuhkan metamodule aktif yang mendukung layout `system/`.
Nonaktifkan YinZero Universal sebelum instalasi. Tes host memakai properti,
filesystem, dan perintah Android palsu; kompatibilitas metamodule dan perilaku
di perangkat belum diverifikasi.
