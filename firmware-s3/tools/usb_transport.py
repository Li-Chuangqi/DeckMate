"""Application USB serial stream without ESP32-S3 modem-control resets."""
import termios
import serial
class USBSerial(serial.Serial):
    # Applying DTR then RTS separately produces the S3 USB-JTAG reset sequence.
    # Application traffic never needs those lines; bootloader tools stay separate.
    def _update_dtr_state(self):pass
    def _update_rts_state(self):pass
    def _reconfigure_port(self,*args,**kwargs):
        super()._reconfigure_port(*args,**kwargs)
        attrs=termios.tcgetattr(self.fd)
        if attrs[2]&termios.HUPCL:
            attrs[2]&=~termios.HUPCL
            termios.tcsetattr(self.fd,termios.TCSANOW,attrs)
