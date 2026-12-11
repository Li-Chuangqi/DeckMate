// Stateful shortcut bridge: observed IME binding; release owned keys on EOF/termination.
import Foundation
import CoreGraphics
import Darwin
struct Binding {var code:CGKeyCode=63;var flags:CGEventFlags = .maskSecondaryFn}
let arguments=CommandLine.arguments
let dryRun=arguments.contains("--dry-run")
let source:CGEventSource?=dryRun ? nil : CGEventSource(stateID:.privateState)
let lock=NSLock()
var held=false,binding=Binding()
let supported:UInt64=CGEventFlags.maskCommand.rawValue|CGEventFlags.maskControl.rawValue|CGEventFlags.maskAlternate.rawValue|CGEventFlags.maskShift.rawValue|CGEventFlags.maskSecondaryFn.rawValue
let modifierCodes:Set<CGKeyCode>=[54,55,56,58,59,60,61,62,63]
let functionCodes:Set<CGKeyCode>=[122,120,99,118,96,97,98,100,101,109,103,111,105,107,113,106,64,79,80,90]
func configure(_ row:[String:Any])->Bool {
 lock.lock();defer{lock.unlock()}
 guard !held,let code=row["keyCode"] as? Int,let flags=row["flags"] as? UInt64,code>=0,code<=127,flags & ~supported==0,
       flags != 0 || functionCodes.contains(CGKeyCode(code)) else{return false}
 binding=Binding(code:CGKeyCode(code),flags:CGEventFlags(rawValue:flags));return true
}
func key(_ down:Bool){
 lock.lock();defer{lock.unlock()}
 if held==down{return}
 if dryRun{held=down;return}
 var flags=CGEventSource.flagsState(.hidSystemState);flags.subtract(binding.flags)
 if down{flags.formUnion(binding.flags)}
 guard let event=CGEvent(keyboardEventSource:source,virtualKey:binding.code,keyDown:down)else{return}
 if modifierCodes.contains(binding.code){event.type = .flagsChanged}
 event.flags=flags;event.setIntegerValueField(.eventSourceUserData,value:0x5333464E)
 if !dryRun{event.post(tap:.cghidEventTap)};held=down
}
if arguments.count==2 && arguments[1]=="status"{print("{\"eventAccess\":\(CGPreflightPostEventAccess()),\"configurableShortcut\":true}");exit(0)}
guard arguments.count>=2,arguments[1]=="serve",dryRun || CGPreflightPostEventAccess()else{FileHandle.standardError.write(Data("accessibility_required\n".utf8));exit(1)}
signal(SIGTERM,SIG_IGN);signal(SIGINT,SIG_IGN)
let termination=DispatchSource.makeSignalSource(signal:SIGTERM,queue:.global());termination.setEventHandler{key(false);exit(0)};termination.resume()
let interrupt=DispatchSource.makeSignalSource(signal:SIGINT,queue:.global());interrupt.setEventHandler{key(false);exit(0)};interrupt.resume()
print("{\"ready\":true}");fflush(stdout)
while let line=readLine(){
 if line.utf8.count<=4096,line.first=="{",let data=line.data(using:.utf8),let row=(try? JSONSerialization.jsonObject(with:data)) as? [String:Any],row["op"] as? String=="configure"{
  let ok=configure(row);print("{\"configured\":\(ok),\"held\":\(held)}")
 }else{
  switch line{case "down":key(true);case "up":key(false);default:key(false)}
  print("{\"held\":\(held)}")
 }
 fflush(stdout)
}
key(false)
