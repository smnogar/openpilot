import threading

from openpilot.common.test import OpenpilotTestCase
from openpilot.cereal import log, messaging
from openpilot.cereal.messaging import SubMaster, PubMaster
from openpilot.selfdrive.ui.soundd import SELFDRIVE_STATE_TIMEOUT, check_selfdrive_timeout_alert, sound_list
from openpilot.selfdrive.ui.sunnypilot.quiet_mode import QuietMode

AudibleAlert = log.SelfdriveState.AudibleAlert


class TestSoundd(OpenpilotTestCase):
  def test_check_selfdrive_timeout_alert(self, mocker):
    sm = SubMaster(['selfdriveState'])
    pm = PubMaster(['selfdriveState'])

    cs = messaging.new_message('selfdriveState')
    cs.selfdriveState.enabled = True
    threading.Timer(0.01, pm.send, args=("selfdriveState", cs)).start()
    sm.update(100)
    assert sm.updated['selfdriveState']

    sm.recv_time['selfdriveState'] = 0
    clock = mocker.patch("openpilot.selfdrive.ui.soundd.time.monotonic", return_value=SELFDRIVE_STATE_TIMEOUT)
    assert not check_selfdrive_timeout_alert(sm)

    clock.return_value = SELFDRIVE_STATE_TIMEOUT + 0.1
    assert check_selfdrive_timeout_alert(sm)

    clock.return_value = SELFDRIVE_STATE_TIMEOUT + 10
    assert not check_selfdrive_timeout_alert(sm)

  def test_quiet_mode(self):
    alerts = {a for a in sound_list if a > 0}  # negative keys are sounds, not alerts
    quiet_mode = QuietMode()

    quiet_mode.enabled = False
    assert {a for a in alerts if quiet_mode.should_play_sound(a)} == alerts
    assert not quiet_mode.should_play_sound(AudibleAlert.none)

    quiet_mode.enabled = True
    assert alerts - {a for a in alerts if quiet_mode.should_play_sound(a)} == {AudibleAlert.engage, AudibleAlert.disengage, AudibleAlert.refuse}
    assert not quiet_mode.should_play_sound(AudibleAlert.none)

  # TODO: add test with micd for checking that soundd actually outputs sounds
