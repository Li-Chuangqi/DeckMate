// Input-source and app metadata only. No focused text, windows, key history or credentials.
import AppKit
import Carbon
import Foundation
struct Provider:Decodable { let id:String;let name:String;let bundles:[String];let names:[String];let requiresSource:Bool }
struct Failure:Error {let code:String}
func property(_ source:TISInputSource,_ key:CFString)->String {
 guard let pointer=TISGetInputSourceProperty(source,key)else{return ""}
 return Unmanaged<CFString>.fromOpaque(pointer).takeUnretainedValue() as String
}
func flag(_ source:TISInputSource,_ key:CFString)->Bool {
 guard let pointer=TISGetInputSourceProperty(source,key)else{return false}
 return CFBooleanGetValue(Unmanaged<CFBoolean>.fromOpaque(pointer).takeUnretainedValue())
}
func sources()->[TISInputSource]{TISCreateInputSourceList(nil,true).takeRetainedValue() as! [TISInputSource]}
func sourceRow(_ s:TISInputSource)->[String:Any]{[
 "id":property(s,kTISPropertyInputSourceID),"bundle":property(s,kTISPropertyBundleID),"name":property(s,kTISPropertyLocalizedName),
 "enabled":flag(s,kTISPropertyInputSourceIsEnabled),"selectable":flag(s,kTISPropertyInputSourceIsSelectCapable)]}
func matches(_ s:TISInputSource,_ p:Provider)->Bool {
 p.bundles.contains(property(s,kTISPropertyBundleID)) || p.names.contains(property(s,kTISPropertyLocalizedName))
}
func installedApps()->[URL]{
 let roots=["/Applications",NSHomeDirectory()+"/Applications","/Library/Input Methods",NSHomeDirectory()+"/Library/Input Methods"]
 return roots.flatMap{root in ((try? FileManager.default.contentsOfDirectory(at:URL(fileURLWithPath:root),includingPropertiesForKeys:nil)) ?? []).filter{$0.pathExtension=="app"}}
}
func application(_ p:Provider)->URL? {
 for url in installedApps(){
  guard let b=Bundle(url:url)else{continue}
  let names=[url.deletingPathExtension().lastPathComponent,b.object(forInfoDictionaryKey:"CFBundleName") as? String ?? "",b.object(forInfoDictionaryKey:"CFBundleDisplayName") as? String ?? ""]
  if p.bundles.contains(b.bundleIdentifier ?? "") || names.contains(where:{p.names.contains($0)}){return url}
 }
 return nil
}
func running(_ bundles:[String])->Bool {NSWorkspace.shared.runningApplications.contains{!$0.isTerminated && bundles.contains($0.bundleIdentifier ?? "")}}
func inspect(_ catalog:[Provider])->[String:Any]{
 let current=TISCopyCurrentKeyboardInputSource().takeRetainedValue(),all=sources()
 let rows=catalog.map{p->[String:Any] in
  let app=application(p),matched=all.filter{matches($0,p)},bundle=app.flatMap{Bundle(url:$0)?.bundleIdentifier}
  let ids=Array(Set(p.bundles+matched.map{property($0,kTISPropertyBundleID)}+[bundle].compactMap{$0}))
  return ["id":p.id,"name":p.name,"installed":app != nil || !matched.isEmpty,"path":app?.path ?? "","bundles":ids,
   "running":running(ids),"current":matches(current,p),"sources":matched.map{sourceRow($0)},"requiresSource":p.requiresSource]
 }
 return ["current":sourceRow(current),"providers":rows]
}
func prepare(_ p:Provider)throws->[String:Any]{
 let all=sources(),matched=all.filter{matches($0,p)},app=application(p)
 guard app != nil || !matched.isEmpty else{throw Failure(code:"speech_provider_not_installed")}
 var launched=false
 let ids=p.bundles+matched.map{property($0,kTISPropertyBundleID)}+[app.flatMap{Bundle(url:$0)?.bundleIdentifier}].compactMap{$0}
 if !running(ids),let app=app {
  let options=NSWorkspace.OpenConfiguration();options.activates=false;var done=false;var failed=false
  NSWorkspace.shared.openApplication(at:app,configuration:options){_,error in failed=error != nil;done=true}
  let limit=Date().addingTimeInterval(3)
  while !done && Date()<limit{RunLoop.current.run(until:Date().addingTimeInterval(0.05))}
  guard done && !failed else{throw Failure(code:"speech_provider_launch_failed")};launched=true
 }
 var switched=false
 if let source=matched.first(where:{flag($0,kTISPropertyInputSourceIsSelectCapable)&&flag($0,kTISPropertyInputSourceIsEnabled)}) ?? matched.first(where:{flag($0,kTISPropertyInputSourceIsSelectCapable)}){
  if !flag(source,kTISPropertyInputSourceIsEnabled){
   for parent in matched where !flag(parent,kTISPropertyInputSourceIsSelectCapable) && !flag(parent,kTISPropertyInputSourceIsEnabled){guard TISEnableInputSource(parent)==noErr else{throw Failure(code:"input_source_enable_failed")}}
   guard TISEnableInputSource(source)==noErr else{throw Failure(code:"input_source_enable_failed")}
  }
  let current=TISCopyCurrentKeyboardInputSource().takeRetainedValue()
  if launched || !matches(current,p){
   guard TISSelectInputSource(source)==noErr else{throw Failure(code:"input_source_selection_failed")};switched=true
  }
  var selected=false
  for _ in 0..<20 {if matches(TISCopyCurrentKeyboardInputSource().takeRetainedValue(),p){selected=true;break};RunLoop.current.run(until:Date().addingTimeInterval(0.05))}
  guard selected else{throw Failure(code:"input_source_selection_failed")}
 }else if p.requiresSource {throw Failure(code:"input_source_unavailable")}
 return ["ok":true,"provider":p.id,"switched":switched,"launched":launched]
}
do {
 let args=CommandLine.arguments
 guard args.count>=3,let data=try? Data(contentsOf:URL(fileURLWithPath:args[2])),data.count<32768,
       let catalog=try? JSONDecoder().decode([Provider].self,from:data),catalog.count==4 else{throw Failure(code:"invalid_provider_catalog")}
 var result:[String:Any]
 if args[1]=="inspect" && args.count==3{result=inspect(catalog)}
 else if args[1]=="prepare" && args.count==4,let p=catalog.first(where:{$0.id==args[3]}){result=try prepare(p)}
 else{throw Failure(code:"invalid_operation")}
 print(String(data:try JSONSerialization.data(withJSONObject:result),encoding:.utf8)!)
}catch{let code=(error as? Failure)?.code ?? "input_source_inspection_failed";FileHandle.standardError.write(Data((code+"\n").utf8));exit(1)}
