from Components.Renderer.Renderer import Renderer
from Components.NimManager import nimmanager
from enigma import eLabel

class TunerLabel(Renderer):
	def __init__(self, tuner_no="0", which="demod"):
		Renderer.__init__(self)
		tuner_no = int(tuner_no) if str(tuner_no).isdigit() else 0
		self.which = which
		if which == "input":
			index = -1
			slotid = 0
			slots = len(nimmanager.nim_slots)
			while slotid < slots:
				slot = nimmanager.nim_slots[slotid]
				inputs = getattr(slot, "inputs", None)
				channel = getattr(slot, "channel", 0)
				if inputs is None or channel < len(inputs):
					index += 1
				if index >= tuner_no:
					break
				slotid += 1
			self.tuner_no = slotid
		else:
			self.tuner_no = int(tuner_no)

	GUI_WIDGET = eLabel

	def postWidgetCreate(self, instance):
		if self.tuner_no < nimmanager.getSlotCount():
			fn = getattr(nimmanager, "getNimSlotInputName", None)
			if callable(fn):
				slot_name = fn(self.tuner_no, self.which == "input")
			else:
				slot_name = f"{chr(65 + self.tuner_no // 2)}{(self.tuner_no % 2) + 1}"
			self.instance.setText(slot_name)
