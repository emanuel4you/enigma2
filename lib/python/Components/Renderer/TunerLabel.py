from Components.Renderer.Label import Label
class TunerLabel(Label):
    def __init__(self, *args):
        Label.__init__(self)
        idx = int(args[0]) if args and str(args[0]).isdigit() else 0
        self.label = f"{chr(65 + idx // 2)}{(idx % 2) + 1}"
    def applySkin(self, desktop, parent):
        res = Label.applySkin(self, desktop, parent)
        self.text = self.label
        return res
