import sys,unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from agent_events import validate_event,merge_event
class Events(unittest.TestCase):
 def test_task_lifecycle(self):
  a=validate_event({'agent':'workbuddy','id':'a','title':'测试','state':'working'},100)
  state=merge_event({},a)
  b=validate_event({'agent':'workbuddy','id':'a','title':'测试','state':'done'},101)
  state=merge_event(state,b);self.assertEqual(len(state['tasks']),1);self.assertEqual(state['tasks'][0]['state'],'done')
 def test_manual_resets_not_inferred(self):
  q=validate_event({'agent':'codex','kind':'quota'},100)
  self.assertIsNone(q['manualResets'])
  self.assertEqual(validate_event({'agent':'codex','kind':'quota','manualResets':0},100)['manualResets'],0)
  for bad in [-1,True,1.5,'2']:
   with self.assertRaises(ValueError):validate_event({'agent':'codex','kind':'quota','manualResets':bad})
 def test_requested_additional_agents_accept_bounded_task_events(self):
  for agent in ['deepseek-harness','muse','claude']:
   with self.subTest(agent=agent):
    value=validate_event({'agent':agent,'id':'live','title':'任务','state':'working'},100)
    self.assertEqual(value['agent'],agent)
 def test_catalog_and_presence_lease(self):
  from agent_events import PROVIDERS
  self.assertEqual(len(PROVIDERS),40)
  for agent in PROVIDERS:
   e=validate_event({'agent':agent,'kind':'presence','running':True,'ttl':30},100)
   self.assertEqual(merge_event({},e)['presences'][agent]['observedAt'],100)
  for ttl in [0,301,True,'30']:
   with self.assertRaises(ValueError):validate_event({'agent':'cline','kind':'presence','running':True,'ttl':ttl})
 def test_untrusted_fields_rejected(self):
  for data in [{'agent':'deepseek'},{'agent':'unsupported'},{'agent':'x'},{'agent':'codex','id':'x','title':'\ud800','state':'working'},{'agent':'grok','state':'done','id':'x','title':'a'*61},{'agent':'grok','kind':'quota','windows':[{'remaining':float('nan')}]}]:
   with self.assertRaises(ValueError):validate_event(data)
if __name__=='__main__':unittest.main()
