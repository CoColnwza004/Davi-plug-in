-- "Install DaviFilm.app": double-click -> password -> done.
-- Built by installers/build_macos_dmg.sh (osacompile); __VERSION__ is filled in there.
on run
	set ver to "__VERSION__"
	set ttl to "DaviFilm " & ver
	set scriptPath to POSIX path of (path to resource "install_payload.sh")
	set payloadPath to POSIX path of (path to resource "payload")

	set resolveOpen to do shell script "pgrep -x Resolve >/dev/null 2>&1 && echo yes || echo no"
	if resolveOpen is "yes" then
		display dialog "DaVinci Resolve เปิดอยู่" & return & "กรุณาปิด Resolve ก่อน แล้วกด \"ติดตั้งต่อ\"" buttons {"ยกเลิก", "ติดตั้งต่อ"} default button 2 cancel button 1 with icon caution with title ttl
	end if

	try
		do shell script "/bin/bash " & quoted form of scriptPath & " " & quoted form of payloadPath with prompt "ใส่รหัสผ่านเครื่องเพื่อติดตั้งปลั๊กอิน DaviFilm" with administrator privileges
	on error errMsg number errNum
		if errNum is -128 then return
		display dialog "ติดตั้งไม่สำเร็จ" & return & return & errMsg buttons {"ตกลง"} default button 1 with icon stop with title ttl
		return
	end try

	display dialog "ติดตั้ง DaviFilm " & ver & " เสร็จแล้ว" & return & return & "เปิด DaVinci Resolve → หน้า Color → Effects → หมวด DaviFilm" & return & "(ลาก \"DaviFilm All-in-One\" ใส่ node)" buttons {"เปิด Resolve", "เสร็จ"} default button 2 with title ttl
	if button returned of result is "เปิด Resolve" then
		do shell script "open -a 'DaVinci Resolve' >/dev/null 2>&1 || true"
	end if
end run
