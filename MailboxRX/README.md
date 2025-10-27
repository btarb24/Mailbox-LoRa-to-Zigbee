HARDWARE: Waveshare ESP32-C6-DEV-KIT-N8  .. main microcontroller. Zigbee
          Seeed Studio Wio E5 mini .. child board receives LoRa and outputs to ESP32 via UART
		  USB power

Description:  Sits in the house (attic) and receives LoRa messages from the mailbox.  The LoRa payload is
              in this format: 787_#_BAT.  #=the id of the reed switch.  BAT = the battery %.  The Wio E5 
			  is left as stock firmware, which will relay the messages to ESP32 via UART. The ESP32 then
			  emits Zigbee messages. It has 3 attributes: Door1 status, Door2 status, Battery level.  The 
			  battery level is of the transmission device in the mailbox, not of this device in the attic.

Language: C++

IDE: Visual Studio Code
Extensions: CMake Tools, ESP-IDF, C/C++

Toolset: https://dl.espressif.com/dl/esp-idf/

Configure VSCode's ESP-IDF extension
Set the ESP-IDF directory:  C:/Espressif/frameworks/esp-idf-v5.5.1/
Set the ESP-IDF Tools directory: C:\Espressif

Run from Start menu: ESP-IDF 5.5 Powershell
CD to the project dir.

ONCE AT START OF PROJECT
	$Env:IDF_PATH = "C:\Espressif\frameworks\esp-idf-v5.5.1"
	cmd /c "$Env:IDF_PATH\export.bat"
	idf.py set-target esp32c6

	MENU CONFIG
	idf.py menuconfig
	Serial flasher config -> 
		Flash size  = 4MB

REBUILD:
idf.py fullclean
idf.py erase_flash flash
NOTE: you can chain commands to idf.py with spaces
NOTE: 'flash' will also perform a build

Remember to remove the Zigbee device from ZHA as needed.

There are 2 lines you can comment out to force the device to forget its pairing status and re-pair.





EXTRA COMMANDS:

Erase flash:
python $Env:IDF_PATH\components\esptool_py\esptool\esptool.py --chip esp32c6 -p COM12 erase_flash

idf.py reconfigure

force paritition table regen:
python $Env:IDF_PATH\components\partition_table\gen_esp32part.py partitions.csv build\partition_table\partition-table.bin

verify partition table:
python $Env:IDF_PATH\components\partition_table\gen_esp32part.py build\partition_table\partition-table.bin

flash:
python $Env:IDF_PATH\components\esptool_py\esptool\esptool.py --chip esp32c6 -p COM12 -b 460800 --before default_reset --after hard_reset write_flash --flash_mode dio --flash_freq 80m --flash_size 2MB 0x0 build\bootloader\bootloader.bin 0x8000 build\partition_table\partition-table.bin 0x20000 build\MailboxRX.bin

monitor:
$Env:PYTHONUTF8 = 1
python $Env:IDF_PATH\tools\idf_monitor.py -p COM12 -b 115200 --target esp32c6 C:\Users\btarb\MailboxRX\build\MailboxRX.elf --force-color > log.txt
